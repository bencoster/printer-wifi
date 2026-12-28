# Adapter firmware

`rtw8821a_fw.bin` (version 42.4.0) is an unmodified file from the linux-firmware
project. SHA-256:
`4693ece655044d96f81bd3f3e8db14dc352b493219c4fd0a75788a6fbd9eac3c`.
The program refuses any other file. If it is missing here, download it from
https://gitlab.com/kernel-firmware/linux-firmware/-/blob/main/rtw88/rtw8821a_fw.bin
into this folder.

Its licence, `LICENCE.rtlwifi-firmware.txt`, allows passing the file on unmodified,
together with that text. The installer does so. The licence's patent grant only covers
use with an open-source operating system, which Windows is not. The source
repository does not hold the file.
