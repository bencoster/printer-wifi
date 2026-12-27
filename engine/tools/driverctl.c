/* SPDX-License-Identifier: BSD-3-Clause
 * Switch the adapter between its Realtek driver and Microsoft's in-box WinUSB.
 * usage: driverctl status | switch | restore  [logfile]
 * switch and restore need admin rights. Only USB 0BDA:A811 is ever touched. */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <stdio.h>
#include <wchar.h>
#include "../usb/usb_dev.h"

#define TARGET_ID     L"USB\\VID_0BDA&PID_A811"
#define WINUSB_HWID   L"USB\\MS_COMP_WINUSB"
#define USBDEV_CLASS  L"{88BAE032-5A81-49F0-BC3D-A4FF138216D6}"
#define NET_CLASS     L"{4D36E972-E325-11CE-BFC1-08002BE10318}"

static FILE *out;

static int fail(const wchar_t *what)
{
	fwprintf(out, L"FAILED %ls: error 0x%08lx\n", what, GetLastError());
	return 1;
}

static int find_target(HDEVINFO devs, SP_DEVINFO_DATA *dev)
{
	SP_DEVINFO_DATA d = { sizeof(d) };
	int found = 0;

	for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &d); i++) {
		wchar_t ids[1024] = { 0 };

		if (!SetupDiGetDeviceRegistryPropertyW(devs, &d, SPDRP_HARDWAREID, NULL,
						       (BYTE *)ids, sizeof(ids) - 4, NULL))
			continue;
		for (wchar_t *p = ids; *p; p += wcslen(p) + 1)
			if (!_wcsicmp(p, TARGET_ID)) {
				*dev = d;
				found++;
				break;
			}
	}
	return found;
}

static void print_status(HDEVINFO devs, SP_DEVINFO_DATA *dev)
{
	wchar_t id[256] = L"?", desc[256] = L"?", svc[256] = L"none";

	SetupDiGetDeviceInstanceIdW(devs, dev, id, 256, NULL);
	SetupDiGetDeviceRegistryPropertyW(devs, dev, SPDRP_DEVICEDESC, NULL, (BYTE *)desc, sizeof(desc), NULL);
	SetupDiGetDeviceRegistryPropertyW(devs, dev, SPDRP_SERVICE, NULL, (BYTE *)svc, sizeof(svc), NULL);
	fwprintf(out, L"%ls\n  %ls\n  driver service: %ls\n", id, desc, svc);
}

static int set_class(HDEVINFO devs, SP_DEVINFO_DATA *dev, const wchar_t *guid)
{
	return SetupDiSetDeviceRegistryPropertyW(devs, dev, SPDRP_CLASSGUID, (const BYTE *)guid,
						 (DWORD)((wcslen(guid) + 1) * sizeof(wchar_t)));
}

static int set_iface_guid(HDEVINFO devs, SP_DEVINFO_DATA *dev, int add)
{
	static const wchar_t multi[] = PRINTERWIFI_IFACE_GUID_STR L"\0";
	HKEY k = SetupDiOpenDevRegKey(devs, dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_SET_VALUE);
	LONG r;

	if (k == INVALID_HANDLE_VALUE)
		return 0;
	r = add ? RegSetValueExW(k, L"DeviceInterfaceGUIDs", 0, REG_MULTI_SZ, (const BYTE *)multi, sizeof(multi))
		: RegDeleteValueW(k, L"DeviceInterfaceGUIDs");
	RegCloseKey(k);
	if (!add && r == ERROR_FILE_NOT_FOUND)
		r = 0;
	SetLastError(r);
	return r == 0;
}

/* Let Windows pick its best match, which is the installed Realtek package. */
static int do_restore(HDEVINFO devs, SP_DEVINFO_DATA *dev)
{
	BOOL reboot = FALSE;

	if (!set_iface_guid(devs, dev, 0))
		fail(L"removing interface id (continuing)");
	if (!set_class(devs, dev, NET_CLASS))
		fail(L"setting device class (continuing)");
	if (!DiInstallDevice(NULL, devs, dev, NULL, 0, &reboot))
		return fail(L"installing the Realtek driver");
	fwprintf(out, L"restored%ls\n", reboot ? L", restart needed" : L"");
	return 0;
}

static int pick_winusb(HDEVINFO devs, SP_DEVINFO_DATA *dev, SP_DRVINFO_DATA_W *drv)
{
	SP_DEVINSTALL_PARAMS_W p = { sizeof(p) };
	UINT n;

	if (!SetupDiGetDeviceInstallParamsW(devs, dev, &p))
		return 0;
	p.Flags |= DI_ENUMSINGLEINF;
	p.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
	n = GetWindowsDirectoryW(p.DriverPath, MAX_PATH);
	if (!n || n > MAX_PATH - 20)
		return 0;
	wcscat(p.DriverPath, L"\\INF\\winusb.inf");
	if (!SetupDiSetDeviceInstallParamsW(devs, dev, &p) ||
	    !SetupDiBuildDriverInfoList(devs, dev, SPDIT_CLASSDRIVER))
		return 0;
	drv->cbSize = sizeof(*drv);
	for (DWORD i = 0; SetupDiEnumDriverInfoW(devs, dev, SPDIT_CLASSDRIVER, i, drv); i++) {
		BYTE buf[4096] = { 0 };
		SP_DRVINFO_DETAIL_DATA_W *det = (void *)buf;

		det->cbSize = sizeof(*det);
		if (!SetupDiGetDriverInfoDetailW(devs, dev, drv, det, sizeof(buf), NULL))
			continue;
		if (!_wcsicmp(det->HardwareID, WINUSB_HWID))
			return 1;
	}
	SetLastError(ERROR_NOT_FOUND);
	return 0;
}

static int do_switch(HDEVINFO devs, SP_DEVINFO_DATA *dev)
{
	SP_DRVINFO_DATA_W drv;
	BOOL reboot = FALSE;

	if (!set_iface_guid(devs, dev, 1))
		return fail(L"setting interface id");
	if (!set_class(devs, dev, USBDEV_CLASS)) {
		fail(L"setting device class");
		goto undo;
	}
	if (!pick_winusb(devs, dev, &drv)) {
		fail(L"finding the WinUSB driver");
		goto undo;
	}
	if (!DiInstallDevice(NULL, devs, dev, &drv, 0, &reboot)) {
		fail(L"installing the WinUSB driver");
		goto undo;
	}
	fwprintf(out, L"switched%ls\n", reboot ? L", restart needed" : L"");
	return 0;
undo:
	fwprintf(out, L"undoing\n");
	do_restore(devs, dev);
	return 1;
}

int wmain(int argc, wchar_t **argv)
{
	SP_DEVINFO_DATA dev = { sizeof(dev) };
	HDEVINFO devs;
	int n, ret = 0;

	out = argc > 2 ? _wfopen(argv[2], L"w, ccs=UTF-8") : stdout;
	if (!out)
		return 2;
	devs = SetupDiGetClassDevsW(NULL, L"USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
	if (devs == INVALID_HANDLE_VALUE)
		return fail(L"listing USB devices");
	n = find_target(devs, &dev);
	if (n != 1) {
		fwprintf(out, L"expected exactly one adapter, found %d\n", n);
		ret = 3;
	} else if (argc > 1 && !wcscmp(argv[1], L"switch")) {
		ret = do_switch(devs, &dev);
	} else if (argc > 1 && !wcscmp(argv[1], L"restore")) {
		ret = do_restore(devs, &dev);
	} else if (argc < 2 || wcscmp(argv[1], L"status")) {
		fwprintf(out, L"usage: driverctl status | switch | restore [logfile]\n");
		ret = 2;
	}
	if (n == 1)
		print_status(devs, &dev);
	SetupDiDestroyDeviceInfoList(devs);
	fflush(out);
	return ret;
}
