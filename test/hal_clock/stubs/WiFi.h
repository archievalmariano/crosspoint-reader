#pragma once
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
struct WiFiStub {
  int status() const { return WL_DISCONNECTED; }
};
inline WiFiStub WiFi;
