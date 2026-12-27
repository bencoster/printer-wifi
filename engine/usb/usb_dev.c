/* SPDX-License-Identifier: BSD-3-Clause
 * WinUSB access to the adapter: open, register read/write. */
#include <windows.h>
#include <objbase.h>
#include <setupapi.h>
#include <winusb.h>
#include <stdio.h>
#include <stdlib.h>
#include "usb_dev.h"

#define VENDOR_REQ 0x05

#define RX_BUFS 8
#define RX_BUF_SIZE 32768

struct rx_slot {
	OVERLAPPED ov;
	int pending;
	uint8_t buf[RX_BUF_SIZE];
};

struct usb_dev {
	HANDLE file;
	WINUSB_INTERFACE_HANDLE usb;
	uint8_t rx_pipe;
	struct rx_slot *rx;
	int rx_next;	/* oldest queued read; they finish in order */
};

static HANDLE open_interface(void)
{
	GUID guid;
	HANDLE h = INVALID_HANDLE_VALUE;
	SP_DEVICE_INTERFACE_DATA ifd = { sizeof(ifd) };
	SP_DEVICE_INTERFACE_DETAIL_DATA_W *det;
	DWORD need = 0, err;
	HDEVINFO devs;

	if (FAILED(CLSIDFromString(PRINTERWIFI_IFACE_GUID_STR, &guid))) {
		SetLastError(ERROR_INVALID_PARAMETER);
		return h;
	}
	devs = SetupDiGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devs == INVALID_HANDLE_VALUE)
		return h;
	if (SetupDiEnumDeviceInterfaces(devs, NULL, &guid, 0, &ifd)) {
		SetupDiGetDeviceInterfaceDetailW(devs, &ifd, NULL, 0, &need, NULL);
		det = need ? malloc(need) : NULL;
		if (det) {
			det->cbSize = sizeof(*det);
			if (SetupDiGetDeviceInterfaceDetailW(devs, &ifd, det, need, NULL, NULL))
				h = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE,
						FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
						OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
		}
		err = GetLastError();
		free(det);
	} else {
		err = GetLastError();
	}
	SetupDiDestroyDeviceInfoList(devs);
	SetLastError(err);
	return h;
}

struct usb_dev *usb_dev_open(unsigned long *err)
{
	struct usb_dev *d = calloc(1, sizeof(*d));
	ULONG timeout = 1000;

	if (!d) {
		*err = ERROR_OUTOFMEMORY;
		return NULL;
	}
	d->file = open_interface();
	/* Without the timeout a stuck transfer would block the radio thread. */
	if (d->file == INVALID_HANDLE_VALUE || !WinUsb_Initialize(d->file, &d->usb) ||
	    !WinUsb_SetPipePolicy(d->usb, 0, PIPE_TRANSFER_TIMEOUT, sizeof(timeout), &timeout)) {
		*err = GetLastError();
		if (d->usb)
			WinUsb_Free(d->usb);
		if (d->file != INVALID_HANDLE_VALUE)
			CloseHandle(d->file);
		free(d);
		return NULL;
	}
	*err = 0;
	return d;
}

void usb_dev_close(struct usb_dev *d)
{
	if (!d)
		return;
	usb_rx_stop(d);
	WinUsb_Free(d->usb);
	CloseHandle(d->file);
	free(d);
}

static int vendor(struct usb_dev *d, UCHAR type, uint16_t addr, void *buf, uint16_t len)
{
	WINUSB_SETUP_PACKET s = { type, VENDOR_REQ, addr, 0, len };
	ULONG done = 0;

	return WinUsb_ControlTransfer(d->usb, s, buf, len, &done, NULL) && done == len ? 0 : -1;
}

static int io_read(void *ctx, uint16_t addr, void *buf, uint16_t len)
{
	return vendor(ctx, 0xc0, addr, buf, len);
}

static int io_write(void *ctx, uint16_t addr, const void *buf, uint16_t len)
{
	return vendor(ctx, 0x40, addr, (void *)buf, len);
}

static void io_sleep(void *ctx, unsigned ms)
{
	(void)ctx;
	Sleep(ms);
}

void usb_dev_reg_io(struct usb_dev *d, struct reg_io *io)
{
	*io = (struct reg_io){ d, io_read, io_write, io_sleep };
}

int usb_dev_print_pipes(struct usb_dev *d)
{
	USB_INTERFACE_DESCRIPTOR desc;

	if (!WinUsb_QueryInterfaceSettings(d->usb, 0, &desc))
		return -1;
	for (UCHAR i = 0; i < desc.bNumEndpoints; i++) {
		WINUSB_PIPE_INFORMATION p;

		if (!WinUsb_QueryPipe(d->usb, 0, i, &p))
			return -1;
		printf("pipe 0x%02x type %d max %u\n", p.PipeId, (int)p.PipeType, p.MaximumPacketSize);
	}
	return 0;
}

int usb_dev_is_high_speed(struct usb_dev *d)
{
	UCHAR speed = 0;
	ULONG len = sizeof(speed);

	return WinUsb_QueryDeviceInformation(d->usb, DEVICE_SPEED, &len, &speed) && speed == HighSpeed;
}

int usb_dev_bulk_pipes(struct usb_dev *d, uint8_t *in, uint8_t out[4])
{
	USB_INTERFACE_DESCRIPTOR desc;
	int n = 0;

	*in = 0;
	if (!WinUsb_QueryInterfaceSettings(d->usb, 0, &desc))
		return -1;
	for (UCHAR i = 0; i < desc.bNumEndpoints; i++) {
		WINUSB_PIPE_INFORMATION p;

		if (!WinUsb_QueryPipe(d->usb, 0, i, &p))
			return -1;
		if (p.PipeType != UsbdPipeTypeBulk)
			continue;
		if (USB_ENDPOINT_DIRECTION_IN(p.PipeId))
			*in = p.PipeId;
		else if (n < 4) {
			UCHAR on = 1;
			ULONG ms = 500;

			/* the chip needs a zero-length packet after a full one */
			if (!WinUsb_SetPipePolicy(d->usb, p.PipeId, SHORT_PACKET_TERMINATE, sizeof(on), &on) ||
			    !WinUsb_SetPipePolicy(d->usb, p.PipeId, PIPE_TRANSFER_TIMEOUT, sizeof(ms), &ms))
				return -1;
			out[n++] = p.PipeId;
		}
	}
	return *in ? n : -1;
}

int usb_bulk_write(struct usb_dev *d, uint8_t pipe, const uint8_t *buf, size_t len)
{
	ULONG sent = 0;

	return WinUsb_WritePipe(d->usb, pipe, (PUCHAR)buf, (ULONG)len, &sent, NULL) && sent == len ? 0 : -1;
}

static int rx_submit(struct usb_dev *d, struct rx_slot *s)
{
	ResetEvent(s->ov.hEvent);
	s->pending = WinUsb_ReadPipe(d->usb, d->rx_pipe, s->buf, RX_BUF_SIZE, NULL, &s->ov) ||
		     GetLastError() == ERROR_IO_PENDING;
	return s->pending ? 0 : -1;
}

int usb_rx_start(struct usb_dev *d, uint8_t pipe)
{
	UCHAR on = 1;

	d->rx = calloc(RX_BUFS, sizeof(*d->rx));
	if (!d->rx)
		return -1;
	d->rx_pipe = pipe;
	d->rx_next = 0;
	WinUsb_SetPipePolicy(d->usb, pipe, RAW_IO, sizeof(on), &on);
	for (int i = 0; i < RX_BUFS; i++) {
		d->rx[i].ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
		if (!d->rx[i].ov.hEvent || rx_submit(d, &d->rx[i])) {
			usb_rx_stop(d);
			return -1;
		}
	}
	return 0;
}

int usb_rx_poll(struct usb_dev *d, unsigned timeout_ms, void *wake, usb_rx_fn fn, void *ctx)
{
	HANDLE h[2] = { d->rx ? d->rx[d->rx_next].ov.hEvent : NULL, wake };
	int n = 0;

	if (!d->rx || !d->rx[d->rx_next].pending)
		return -1;
	if (WaitForMultipleObjects(wake ? 2 : 1, h, FALSE, timeout_ms) != WAIT_OBJECT_0)
		return 0;
	while (n < RX_BUFS) {
		struct rx_slot *s = &d->rx[d->rx_next];
		DWORD len = 0;

		if (!WinUsb_GetOverlappedResult(d->usb, &s->ov, &len, FALSE)) {
			if (GetLastError() == ERROR_IO_INCOMPLETE)
				break;
			s->pending = 0;
			if (GetLastError() != ERROR_SEM_TIMEOUT)
				return -1;
			len = 0;
		}
		if (len)
			fn(ctx, s->buf, len);
		if (rx_submit(d, s))
			return -1;
		d->rx_next = (d->rx_next + 1) % RX_BUFS;
		n++;
	}
	return n;
}

void usb_rx_stop(struct usb_dev *d)
{
	if (!d->rx)
		return;
	WinUsb_AbortPipe(d->usb, d->rx_pipe);
	for (int i = 0; i < RX_BUFS; i++) {
		struct rx_slot *s = &d->rx[i];
		DWORD len;

		if (s->pending)
			WinUsb_GetOverlappedResult(d->usb, &s->ov, &len, TRUE);
		if (s->ov.hEvent)
			CloseHandle(s->ov.hEvent);
	}
	free(d->rx);
	d->rx = NULL;
}
