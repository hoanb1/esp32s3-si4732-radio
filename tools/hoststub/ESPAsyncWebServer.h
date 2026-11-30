// Just enough of ESPAsyncWebServer to call a registered GET handler from a host test
#pragma once
#include <map>
#include <string>
#include "Arduino.h"

#define HTTP_GET 1

struct AsyncWebParameter {
  String v;
  const String &value() const { return v; }
};

struct AsyncWebServerRequest {
  std::map<std::string, AsyncWebParameter> params;
  std::string body;
  bool hasParam(const char *name) const { return params.count(name); }
  const AsyncWebParameter *getParam(const char *name) { return &params[name]; }
  void send(int, const char *, const char *text) { body = text; }
};

struct AsyncWebServer {
  void (*handler)(AsyncWebServerRequest *) = nullptr;
  void on(const char *, int, void (*h)(AsyncWebServerRequest *)) { handler = h; }
};
