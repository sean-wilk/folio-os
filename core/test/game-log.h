#pragma once

// Real records on a disposable card. No USB, SD or screen code is stubbed in the logger.
static void gameLogTest() {
  GameLog log;
  log.begin();
  assert(!log.enabled() && !log.count() && !log.damaged());
  assert(!strcmp(log.query(""), "FOLIO GAME OFF"));
  auto input = [&](int from, int to, K key, unsigned n) {
    log.afterFrame(from, to, key, n * 200, 17, 8, 176, n % 10 == 0, n);
  };
  input(0, 0, K::Open, 0);
  assert(!log.count());
  assert(log.toggle());
  input(-1, -1, K::Left, 8);
  input(-1, 2, K::Open, 9);
  input(2, 2, K::Back, 9);
  input(2, 2, K::Power, 9);
  assert(!log.count());
  for (unsigned n = 10; n < 530; ++n) input(2, 2, K::Right, n);
  assert(log.count() == 512 && !log.get(512));
  assert(log.get(0)->at == 3600 && log.get(511)->at == 529 * 200);
  GameLog saved;
  saved.begin();
  assert(saved.enabled() && !saved.count()); // Never write in the middle of a game.
  input(2, -1, K::Back, 529);
  saved.begin();
  assert(saved.count() == 512 && saved.get(511)->key == unsigned(K::Right));
  const std::string revision = std::string(saved.query("")).substr(14, 8);
  assert(!strcmp(saved.query(" no"), "FOLIO GAME RANGE"));
  assert(!strcmp(saved.query((" " + revision + " 01").c_str()), "FOLIO GAME RANGE"));
  assert(!strcmp(saved.query((" " + revision + " 512").c_str()), "FOLIO GAME RANGE"));
  saved.afterFrame(0, 0, K::Open, 5, 17, 5, 400, true, 0);
  assert(!strcmp(saved.query((" " + revision + " 1").c_str()), "FOLIO GAME CHANGED"));
  assert(saved.toggle() && !saved.enabled() && !strcmp(saved.query(""), "FOLIO GAME OFF"));
  saved.begin();
  assert(!saved.enabled() && saved.count() == 512);
  assert(saved.clear());
  saved.begin();
  assert(!saved.enabled() && !saved.count());
  auto path = Storage.mount + "/Folio/core/game-time.bin";
  std::fstream bad(path, std::ios::in | std::ios::out | std::ios::binary);
  bad.seekp(4);
  bad.put(1);  // Flipped opt-in bit without a valid checksum.
  bad.close();
  saved.begin();
  assert(saved.damaged() && !saved.enabled());
  assert(!strcmp(saved.query(""), "FOLIO GAME OFF"));
  file("/Folio/core/game-time.bin", "incomplete");
  saved.begin();
  assert(saved.damaged() && !saved.enabled() && !saved.toggle());
  assert(saved.clear());
  saved.begin();
  assert(!saved.damaged() && saved.count() == 0);
  std::cout << "PASS · game timings opt-in, ring, deferred writes, USB revision, clear and torn log\n";
}
