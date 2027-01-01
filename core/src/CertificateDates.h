#pragma once
#include <tuple>
#include <ctime>

namespace core {
// This SDK verifies hostname and trust with its CA bundle but was built without
// MBEDTLS_HAVE_TIME_DATE. Enforce the validity interval of every presented
// certificate on the same connection before HTTP can send a request.
template <class Certificate>
bool currentChain(const Certificate* cert, const std::tm& utc) {
  if (!cert || utc.tm_year + 1900 < 2026) return false;
  const auto now =
      std::make_tuple(utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);
  auto stamp = [](const auto& t) { return std::make_tuple(t.year, t.mon, t.day, t.hour, t.min, t.sec); };
  for (; cert; cert = cert->next)
    if (now < stamp(cert->valid_from) || now > stamp(cert->valid_to)) return false;
  return true;
}
}  // namespace core
