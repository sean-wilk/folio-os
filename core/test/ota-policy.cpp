#include "OtaPolicy.h"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>
using namespace core::ota;
using Bytes = std::vector<uint8_t>;
static Bytes load(const char* path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return Bytes{std::istreambuf_iterator<char>(file), {}};
}
struct Fake {
  unsigned calls = 0, fail = 0;
  bool permitted = true, power = true, selected = false, aborted = false, finished = false;
  bool pending = true, confirmed = false, rolled = false;
  Bytes backup;
  bool step() { return ++calls != fail; }
  bool safe() { return permitted && step(); }
  bool powered() { return power && step(); }
  bool begin(size_t) { return step(); }
  bool write(const uint8_t* b, size_t n) {
    if (!step()) return false;
    backup.insert(backup.end(), b, b + n);
    return true;
  }
  void abort() { aborted = true; }
  bool finish() {
    finished = step();
    return finished;
  }
  bool readback(const Release& r) {
    return step() && finished && backup.size() == r.bytes && hashMatches(backup.data(), backup.size(), r);
  }
  bool select() {
    assert(finished);
    selected = step();
    return selected;
  }
  bool trial() { return pending; }
  bool safeTrial() { return step(); }
  bool confirm() {
    confirmed = step();
    return confirmed;
  }
  void rollback() { rolled = true; }
};

int main(int argc, char** argv) {
  assert(argc == 9);
  assert(stableBattery(60, 3800) && !stableBattery(59, 3800) && !stableBattery(100, 0) &&
         !stableBattery(110, 4000) && !stableBattery(70, 4500));
  auto key = load(argv[1]), raw = load(argv[2]), sig = load(argv[3]), image = load(argv[4]);
  assert(key.size() == 32);
  Release r;
  auto verify = [&](const char* installed) {
    return check(key.data(), installed, raw.data(), raw.size(), sig.data(), sig.size(), r);
  };
  if (!strcmp(argv[8], "reject")) {
    assert(verify(argv[6]) == Result::Refused);
    return 0;
  }
  assert(verify(argv[7]) == Result::Current);
  assert(verify("999999.0.0") == Result::Refused);
  sig[0] ^= 1;
  assert(verify(argv[6]) == Result::Refused);
  sig[0] ^= 1;
  assert(verify(argv[6]) == Result::Available);
  const char* id = "FolioCore/0.0.0/x4c/daily";
  auto apply = [&](Fake& f, bool approval = true) {
    return install(f, r, image.data(), image.size(), id, argv[5], approval);
  };
  Fake fixture;
  assert(apply(fixture, false) == Result::Invalid && !fixture.calls);
  image[128] ^= 1;
  assert(apply(fixture) == Result::Invalid && !fixture.calls);
  image[128] ^= 1;
  if (!strcmp(argv[8], "bad-image")) {
    assert(apply(fixture) == Result::Invalid && !fixture.calls);
    return 0;
  }
  fixture.permitted = false;
  assert(apply(fixture) == Result::Layout && fixture.backup.empty());
  fixture.permitted = true;
  fixture.power = false;
  assert(apply(fixture) == Result::Power && fixture.backup.empty());
  Fake success;
  assert(apply(success) == Result::Restart && success.selected && success.backup == image);
  // Fail every operation of a small install. For a multi-megabyte cross
  // build also verify beginning, middle and final transaction boundaries.
  for (unsigned i = 1; i <= success.calls; ++i) {
    if (success.calls > 100 && i > 8 && i < success.calls - 8 && i != success.calls / 2) continue;
    Fake f;
    f.fail = i;
    assert(apply(f) != Result::Restart && !f.selected);
  }
  for (unsigned fail = 0; fail <= 2; ++fail) {
    Fake trial;
    trial.fail = fail;
    assert(validateTrial(trial, true) == !fail);
    assert(trial.confirmed == !fail && trial.rolled == !!fail);
  }
  Fake unhealthy;
  assert(!validateTrial(unhealthy, false) && unhealthy.rolled && !unhealthy.confirmed);
  Fake normal;
  normal.pending = false;
  assert(validateTrial(normal, false) && !normal.rolled && !normal.confirmed);
  assert(records({3, 2, true}, {2, 2, true}, A, false));
  assert(records({4, 1, true}, {3, 2, true}, B, true));
  assert(records({3, 2, true}, {4, 4, true}, A, false));
  assert(!records({3, 2, true}, {2, 2, false}, A, false));
  assert(!records({3, 2, true}, {2, 2, true}, B, false));
  assert(!records({3, 1, true}, {2, 2, true}, A, false));
  assert(!records({3, 2, true}, {4, 1, true}, A, false));
  assert(!records({3, 2, true}, {2, 2, true}, 0x7f0000, false));
  std::cout << "Verified " << r.bytes << " bytes, fault handling and trial decisions\n";
}
