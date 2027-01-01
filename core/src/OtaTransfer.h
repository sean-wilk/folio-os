#pragma once
#include "OtaDevice.h"
#include "SoftwareUpdate.h"
#include "WifiStation.h"
#include <HTTPClient.h>
#include <memory>

namespace core::ota {
// This client never receives the Relay host, saved bearer token, redirects
// or instructions from an app. The origin and channel are part of the build.
template <class TLS>
size_t request(const char* file, uint8_t* dst, size_t max, size_t exact = 0) {
  TLS client;
  client.setCACertBundle(_binary_x509_crt_bundle_start,
                         _binary_x509_crt_bundle_end - _binary_x509_crt_bundle_start);
  client.setHandshakeTimeout(12);
  HTTPClient http;
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(12000);
  http.setTimeout(12000);
  http.setReuse(false);
  String url = String("https://") + pins::Host + "/classic/daily/" + file;
  if (!http.begin(client, url)) return 0;
  const char* headers[] = {"Transfer-Encoding", "Content-Encoding"};
  http.collectHeaders(headers, 2);
  if (http.GET() != 200 || http.hasHeader("Transfer-Encoding") || http.hasHeader("Content-Encoding")) return 0;
  int length = http.getSize();
  if (length <= 0 || size_t(length) > max || (exact && size_t(length) != exact)) return 0;
  auto* stream = http.getStreamPtr();
  if (!stream) return 0;
  size_t n = 0;
  const auto started = millis();
  auto last = started;
  while (n < size_t(length)) {
    auto now = millis();
    if (now - started > 150000 || now - last > 12000) return 0;
    const auto available = stream->available();
    if (available <= 0) {
      if (!stream->connected()) return 0;
      delay(5);
      continue;
    }
    int count = stream->read(dst + n, std::min<size_t>(available, length - n));
    if (count <= 0) return 0;
    n += count;
    last = now;
  }
  return n;
}

struct Shutdown {
  ~Shutdown() {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
  }
};
template <class TLS>
Result run(SoftwareUpdate& screen, const WifiProfiles& network, bool (*clockReady)(), bool (*powered)(),
           void (*writing)(), const char* identity) {
  const bool approved = screen.view == SoftwareUpdate::View::Downloading;
  if (!approved && screen.view != SoftwareUpdate::View::Checking) return Result::Refused;
  if (approved && !powered()) return Result::Power;
  if (!network.valid()) return Result::Network;
  auto& r = screen.release;
  std::unique_ptr<uint8_t, decltype(&heap_caps_free)> image(nullptr, heap_caps_free);
  {
    Shutdown shutdown;
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    std::atomic<bool> cancel{false};
    WifiStation station{cancel};
    if (!joinSaved(station, network, 12000u) || !clockReady()) return Result::Network;
    uint8_t raw[256], sig[64];
    auto n = request<TLS>("release.json", raw, sizeof raw);
    if (!n || !request<TLS>("release.sig", sig, sizeof sig, sizeof sig)) return Result::Network;
    Release offered;
    auto result = check(pins::Key, FOLIO_VERSION, raw, n, sig, sizeof sig, offered);
    if (result != Result::Available) return result;
    if (!approved) {
      if (!Device{}.safe()) return Result::Layout;
      r = offered;
      return result;
    }
    // Do not install a different release if the feed changed during review.
    if (strcmp(r.version, offered.version) || strcmp(r.hash, offered.hash) || r.bytes != offered.bytes)
      return Result::Refused;
    image.reset(static_cast<uint8_t*>(heap_caps_malloc(r.bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
    if (!image) return Result::Memory;
    char name[70];
    snprintf(name, sizeof name, "%s.bin", r.hash);
    if (!request<TLS>(name, image.get(), r.bytes, r.bytes)) return Result::Download;
  }
  writing();
  Device d(powered);
  return install(d, r, image.get(), r.bytes, identity, pins::Tag, approved);
}
}  // namespace core::ota
