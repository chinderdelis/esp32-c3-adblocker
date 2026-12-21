# Changelog

## 1.4.0

First release of this fork, based on version 1.3.0 of 9M2PJU/9M2PJU-ESP32-C3-AdBlocker.

- The board downloads the block lists from their maintainers, merges them and removes
  duplicates; refresh every 168 hours.
- Hosts, plain domain and Adblock list formats.
- Status LED.
- WiFi portal with network list and Rescan button.
- Single release binary and web flasher, without bundled block lists.
- Removed donation buttons, prebuilt lists and prebuilt binaries of the original project.
