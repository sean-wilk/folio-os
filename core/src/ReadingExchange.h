#pragma once
#include "Inbox.h"
#include "ReadingCodec.h"

namespace core {
// An exchange is scoped to one link and one Wi-Fi session. Only poll() on
// the foreground thread can touch the card. The worker sees an immutable
// scan, never paths, credentials or article bodies from an HTTP request.
class ReadingExchange : private ReadingCodec {
  using State = ReadingState;
  static constexpr const char* ConsentKey = "relay-reading";
  static constexpr const char* More = "Large inbox. Sync now checks all articles.";
  static constexpr const char* Changed = "Reading changed. Close it and sync again.";
  static constexpr const char* Card = "Incomplete scan. Check your card and retry.";
  static constexpr const char* Invalid = "Could not verify places. Retry or check Relay.";
  static constexpr const char* Conflict = "Two places saved. Choose Review changes.";
  static constexpr const char* NewList = "List kept in Relay. Sync now replaces it.";
  static constexpr unsigned Block = 16384;
  struct Local {
    Key key;
    int index;
    uint32_t extent = 0;
    ReadingPlace here, base, accepted;
    bool keep = false;
  };
  struct Base {
    uint8_t stamp[32];
    Key key;
    ReadingPlace place;
  };
  struct Receipt {
    uint8_t stamp[32]{}, hash[32]{};
    uint32_t revision = 0;
  } published, next;
  struct Permission {
    uint8_t stamp[32]{}, flags = 0, check = 0;
  };
  uint8_t stamp[32]{};
  Rows<Local> local;
  Message names;
  Rows<Remote> titles;
  State choice;
  State::Conflict review;
  Library* books = nullptr;
  Inbox* active = nullptr;
  std::unique_ptr<Inbox> articles;
  std::unique_ptr<RelayExport::Sha> hash;
  BookFile book;
  HalMemory::PsramBuffer chunk;
  ReadingPlace place;
  unsigned offset = 0, bytes = 0, version = 0, generation = 0, visited = 0;
  unsigned remoteBooks = 0;
  // A delivery can finish before the card index is rebuilt. Its path and
  // digest are supplied only by the foreground after verification on disk.
  const char* received = nullptr;
  Key receivedKey;
  unsigned receivedBytes = 0;
  folio::Record<uint32_t> scanCursor;
  uint32_t startAt = 0;
  int resumeAt = -1, bookLimit = 0;
  unsigned bookBytes = 0;
  int article = 0, file = 0;
  bool started = false, wrote = false, namesSaved = false, update = false, didCommit = false;
  bool unread = false, deferred = false;
  bool allowTitles = false, allowPlaces = false, missingTitles = false, missingPlaces = false;
  const char* problem = nullptr;
  const char* articleWarning = nullptr;
  enum class Stage { Idle, Scan, Commit, Failed };
  std::atomic<Stage> stage{Stage::Idle};

  // Both the record's stored key and its link binding must match. A lost
  // baseline means "ask", never "whichever side has the highest page wins".
  bool base(Local& row, bool save) {
    char hex[65], id[42];
    row.key.hex(hex);
    snprintf(id, sizeof(id), "read_%c_%.32s", row.key.kind, hex);
    folio::Record<Base> record;
    Base value{};
    bool seen = record.load(id, 1, value);
    if (record.failed()) return false;
    if (seen && value.key == row.key && !memcmp(stamp, value.stamp, 32)) {
      if (!save)
        row.base = value.place;
      else if (value.place == row.accepted)
        return true;
    }
    if (!save) return true;
    memcpy(value.stamp, stamp, 32);
    value.key = row.key;
    value.place = row.accepted;
    return record.save(value);
  }
  bool remember(const Key& key, int index, ReadingPlace here, unsigned extent = 0) {
    if (!here.section && !remote.find(key)) return true;
    // One edition can be present under more than one name. Do not
    // backfill a different copy or silently choose between their marks.
    auto* item = local.find(key);
    if (item) {
      if (item->here == here) return true;
      problem = "Duplicate copies have different places.";
      return false;
    }
    item = local.append(key);
    if (!item) {
      problem = "Over 1,000 places. No places sent.";
      return false;
    }
    item->index = index;
    item->extent = extent;
    item->here = here;
    return base(*item, false);
  }
  bool withinBudget(uint64_t n) {
    if (manual) return true;
    if (n > 8u * 1024u * 1024u - bytes) {
      problem = More;
      return false;
    }
    bytes += unsigned(n);
    return true;
  }
  bool skipArticles() {
    // Article inspection runs before any books. Discard the entire partial
    // report, including staged article places, and leave Relay's rows intact.
    // A bad clip or a large inbox must not block a separate book comparison.
    if (manual && !allowPlaces) return false;
    local.count = 0;
    allowTitles = false;
    deferred = true;
    articleWarning = problem ? problem : "Check articles on card. Title list kept.";
    problem = nullptr;
    articles.reset();
    return true;
  }
  bool inspectArticle() {
    Key key;
    key.kind = 'A';
    HalMemory::PsramBuffer text;
    unsigned n;
    if (!articles->inspect(article, text, n) || !withinBudget(n) || !digest(text.get(), n, key.hash))
      return false;
    if (allowTitles && !titles.find(key)) {
      const auto& item = articles->listedItem(article);
      if (!titles.append(key)) {
        problem = "Over 1,000 article titles. No titles sent.";
        return false;
      }
      // The existing clip validator already checks Unicode and line limits.
      // Replace C1 controls and Unicode separators rejected by the web codec.
      char label[sizeof(item.title)]{};
      char* out = label;
      for (const uint8_t* p = (const uint8_t*)item.title; *p;) {
        if (*p == 194 && p[1] < 160) {
          *out++ = ' ';
          p += 2;
        } else if (*p == 226 && p[1] == 128 && (p[2] == 168 || p[2] == 169)) {
          *out++ = ' ';
          p += 3;
        } else
          *out++ = *p++;
      }
      if (!label[strspn(label, " ")]) strcpy(label, "Article");
      if (!names.add(key, label, {})) return false;
    }
    if (allowPlaces) {
      ReadingPlace here;
      Remote* shared = remote.find(key);
      auto valid = [&](uint32_t at) { return at <= n && (at == n || (text[at] & 0xc0) != 0x80); };
      if (!articles->place(article, here) || !valid(here.anchor)) return false;
      if (shared && !valid(shared->place.anchor)) {
        problem = Invalid;
        return false;
      }
      if (!remember(key, article, here, n)) return false;
    }
    ++article;
    return true;
  }
  bool inspectBook() {
    const int slot = (file + startAt) % books->count();
    if (!offset) {
      const char* path = books->path(slot);
      const char* ext = strrchr(path, '.');
      if (!ext || strcasecmp(ext, ".epub")) {
        ++file;
        return true;
      }
      char id[30];
      uint32_t sig;
      Library::BookMarkers records;
      if (!book.open(path) || !book.identity(path, id, sig) || !records.load(id, sig, place)) return false;
      // The full scan checks opened books first. A bounded wake visits
      // its window once and skips unopened books when all marks match.
      if (manual ? bool(place.section) == unread : !place.section && !remoteBooks) {
        book.close();
        ++file;
        return true;
      }
      if (book.size() > UINT32_MAX) return false;
      // Rotate from the first deferred edition on the next wake. Give
      // one large supported EPUB its own turn rather than skipping it forever.
      constexpr unsigned normal = 8u * 1024u * 1024u;
      if (!manual && (book.size() > BookJob::Max || (bookBytes && bookBytes + book.size() > normal))) {
        deferred = true;
        if (resumeAt < 0 && book.size() <= BookJob::Max) resumeAt = slot;
        book.close();
        ++file;
        return true;
      }
      if (!manual) bookBytes += unsigned(book.size());
      if (!hash->begin()) return false;
    }
    auto amount = unsigned(std::min<uint64_t>(Block, book.size() - offset));
    if (book.readAt(offset, chunk.get(), amount) != int(amount) || !hash->add(chunk.get(), amount))
      return false;
    offset += amount;
    if (offset < book.size()) return true;
    Key key;
    key.kind = 'B';
    if (!hash->end(key.hash)) return false;
    if (remoteBooks && remote.find(key) && !local.find(key)) --remoteBooks;
    if (!remember(key, slot, place)) return false;
    book.close();
    ++file;
    offset = 0;
    return true;
  }
  bool scanDelivery() {
    // Compare only this file. A broken unrelated article, full card index or
    // background hash budget cannot prevent the first open resuming a book.
    BookFile f;
    char id[30];
    uint32_t sig;
    Library::BookMarkers records;
    if (!local.begin() || !f.open(received) || f.size() != receivedBytes ||
        !f.identity(received, id, sig) || !records.load(id, sig, place) ||
        !remember(receivedKey, -1, place)) return false;
    stage = Stage::Idle;
    return true;
  }
  bool scan() {
    if (received) return scanDelivery();
    if (!started) {
      started = true;
      if (allowPlaces) {
        if (books->incomplete() || !local.begin()) return false;
        bookLimit = books->count();
        if (!manual && bookLimit) {
          uint32_t rank = 0, cursor = 0;
          for (int i = 0; i < bookLimit; ++i) {
            if (books->openedRank(i) <= rank) continue;
            rank = books->openedRank(i);
            startAt = unsigned(i);
          }
          // A newly opened edition gets the first turn. Subsequent wakes
          // keep rotating even when the most recent book fills the budget.
          if (scanCursor.load("read_cursor", rank, cursor) && cursor < unsigned(bookLimit)) startAt = cursor;
          if (bookLimit > 150) {
            bookLimit = 150;
            deferred = true;
          }
        }
        hash.reset(new (std::nothrow) RelayExport::Sha);
        chunk = HalMemory::allocatePsram(Block);
        if (!hash || !chunk) return false;
        for (unsigned i = 0; i < remote.count; ++i)
          if (remote.at(i).key.kind == 'B') ++remoteBooks;
      }
      if (allowTitles) {
        folio::Record<Receipt> rec;
        rec.load("read_titles", 1, published);
        if (rec.failed() || !names.begin(true) || !titles.begin()) return skipArticles();
      }
      articles.reset(new (std::nothrow) Inbox);
      if (!articles) return skipArticles();
      articles->begin();
      articles->open(Inbox::List::Articles);
      if (!articles->complete()) return skipArticles();
      if (!manual && articles->listed() > 100) {
        problem = More;
        return skipArticles();
      }
      return true;
    }
    if (articles && article < articles->listed()) return inspectArticle() || skipArticles();
    if (allowPlaces) {
      if (file < bookLimit && (!unread || remoteBooks)) return inspectBook();
      if (manual && !unread && remoteBooks) {
        unread = true;
        file = 0;
        return true;
      }
    }
    stage = Stage::Idle;
    return true;
  }
  bool merge(uint32_t revision) {
    for (unsigned i = 0; i < local.count; ++i) {
      auto& row = local.at(i);
      auto* other = remote.find(row.key);
      const auto localPlace = row.here;
      const auto shared = other ? other->place : ReadingPlace{};
      if (!other) {
        other = remote.append(row.key);
        if (!other) {
          problem = "Over 1,000 places. No places sent.";
          return false;
        }
      }
      if (shared == localPlace || !localPlace.section || (localPlace == row.base && shared.section))
        row.accepted = shared;
      else if (!shared.section || shared == row.base)
        row.accepted = localPlace;
      else {
        const auto& answer = choice.conflict;
        if (manual && answer.decision != State::Undecided &&
            answer.matches(row.key.kind, row.key.hash, revision, localPlace, shared)) {
          row.accepted = answer.decision == State::Relay ? shared : localPlace;
        } else {
          if (!review.kind) {
            review.kind = row.key.kind;
            memcpy(review.hash, row.key.hash, 32);
            review.local = localPlace;
            review.remote = shared;
            review.revision = revision;
            review.extent = row.extent;
          }
          continue;
        }
      }
      if (!(row.accepted == shared)) {
        update = true;
        other->place = row.accepted;
      }
      row.keep = true;
    }
    if (review.kind && update) ++review.revision;
    return true;
  }
  bool restore(Local& row) {
    if (row.key.kind == 'A') {
      ReadingPlace before;
      if (!articles->place(row.index, before) || !(before == row.here)) return false;
      wrote = true;
      return articles->place(row.index, before, &row.accepted);
    }
    const char* path = received ? received : books->path(row.index);
    BookFile f;
    uint32_t sig;
    char id[30];
    Library::BookMarkers records;
    ReadingPlace before;
    if (!f.open(path) || !f.identity(path, id, sig) || !records.load(id, sig, before) ||
        !(before == row.here))
      return false;
    // A malformed section must not invalidate the previous local bookmark.
    auto catalog = HalMemory::allocatePsram(512 * 1024);
    auto work = HalMemory::allocatePsram(768 * 1024);
    if (!catalog || !work) return false;
    fb::Arena arena, scratch;
    arena.init(catalog.get(), 512 * 1024);
    scratch.init(work.get(), 768 * 1024);
    fb::Book epub;
    if (epub.open(f, arena, scratch) != Status::Ok || row.accepted.section > epub.spineCount()) return false;
    // An anchor counts displayed Unicode characters, never bytes. Even
    // before layout, it cannot exceed the size of the source spine item.
    const auto* section = epub.spineItem(row.accepted.section - 1);
    const auto* entry = section && section->href ? epub.zip().find(section->href) : nullptr;
    if (!entry || row.accepted.anchor > entry->uncompressedSize) {
      problem = Invalid;
      return false;
    }
    return records.apply(row.accepted);
  }
  bool commit() {
    if (visited < local.count) {
      auto& row = local.at(visited++);
      if (!row.keep) {
        if (review.matches(row.key.kind, row.key.hash, review.revision, row.here, review.remote)) {
          const auto* title = row.key.kind == 'A' ? articles->listedItem(row.index).title
                              : received          ? strrchr(received, '/') + 1
                                                  : books->name(row.index);
          snprintf(review.title, sizeof(review.title), "%s", title);
        }
        return true;
      }
      if (!(row.here == row.accepted) && !restore(row)) return false;
      return row.base == row.accepted || base(row, true);
    }
    if (namesSaved) {
      folio::Record<Receipt> rec;
      Receipt old;
      rec.load("read_titles", 1, old);
      if (!rec.save(next)) return false;
    }
    if (!manual && !received && allowPlaces && bookLimit && !scanCursor.failed()) {
      uint32_t nextSlot = resumeAt >= 0 ? unsigned(resumeAt)
                          : bookLimit < books->count() ? (startAt + bookLimit) % books->count()
                                                       : startAt;
      if (nextSlot != startAt && !scanCursor.save(nextSlot)) return false;
    }
    didCommit = true;
    stage = Stage::Idle;
    return true;
  }

 public:
  bool manual = false;
  bool requested = false;
  bool deliveryOnly = false;
  template <typename Prefs>
  static bool clear(Prefs& prefs) {
    return !prefs.isKey(ConsentKey) || prefs.remove(ConsentKey);
  }
  template <typename Prefs>
  static uint8_t consent(Prefs& prefs, const RelayConfig& cfg) {
    Permission value;
    uint8_t current[32];
    if (prefs.getBytesLength(ConsentKey) != sizeof(value) ||
        prefs.getBytes(ConsentKey, reinterpret_cast<uint8_t*>(&value), sizeof(value)) != sizeof(value) ||
        !RelayExport::binding(cfg, current) || memcmp(current, value.stamp, sizeof(current)) ||
        value.check != uint8_t(~value.flags) || value.flags > (State::Articles | State::Progress))
      return 0;
    return value.flags;
  }
  template <typename Prefs>
  static bool change(Prefs& prefs, const RelayConfig& cfg, uint8_t flags) {
    if (!flags) return clear(prefs);
    Permission value;
    value.flags = flags;
    value.check = uint8_t(~flags);
    return RelayExport::binding(cfg, value.stamp) &&
           prefs.putBytes(ConsentKey, reinterpret_cast<const uint8_t*>(&value), sizeof(value)) ==
               sizeof(value) &&
           consent(prefs, cfg) == flags;
  }
  bool start(const RelayConfig& cfg, Library* lib, Inbox* inbox, const State& settings, bool explicitCheck) {
    books = lib;
    active = inbox;
    choice = settings;
    if (explicitCheck && choice.conflict.decision != State::Undecided) choice.consent &= State::Progress;
    manual = explicitCheck;
    if (!books || !active || !choice.consent || !RelayExport::binding(cfg, stamp)) return false;
    version = books->version();
    generation = Inbox::version();
    return true;
  }
  bool incoming(const RelayItem::BookPath& path, const char* hex, unsigned n) {
    if (requested || !(choice.consent & State::Progress) || strncmp(path, "/Books/", 7) ||
        !hex || !BookJob::hex(hex)) return false;
    received = path;
    receivedBytes = n;
    receivedKey.kind = 'B';
    for (unsigned i = 0; i < 32; ++i)
      receivedKey.hash[i] = (strchr(RelayConfig::Hex, hex[2 * i]) - RelayConfig::Hex) * 16 +
                            (strchr(RelayConfig::Hex, hex[2 * i + 1]) - RelayConfig::Hex);
    choice.consent = State::Progress;
    return true;
  }
  bool placesChecked() const {
    return didCommit && allowPlaces && !received && !review.kind && !deferred && !problem;
  }
  void poll() {
    const Stage task = stage.load();
    if (task != Stage::Scan && task != Stage::Commit) return;
    if (version != books->version() || generation != Inbox::version() || books->current() ||
        active->reading()) {
      problem = Changed;
      stage = Stage::Failed;
      return;
    }
    if (!(task == Stage::Scan ? scan() : commit())) {
      if (!problem) problem = task == Stage::Scan ? Card : "Could not save all places. Check the card.";
      stage = Stage::Failed;
    }
  }
  const char* finish(State& ui, int code) {
    book.close();
    if (wrote) active->placesChanged();
    ui.conflict.decision = State::Undecided;
    if (deliveryOnly) return "This link receives files only. Use your primary Classic.";
    if (didCommit && allowPlaces && (review.kind || (!received && !deferred) ||
        (received && ui.conflict.kind == 'B' && !memcmp(ui.conflict.hash, receivedKey.hash, 32))))
      ui.conflict = review;
    if (problem) return problem;
    if (code == 409) return "Relay changed. Sync again to compare.";
    if (code == 403 || missingPlaces || missingTitles)
      return missingTitles && !missingPlaces   ? "Allow article titles in your web library."
             : missingPlaces && !missingTitles ? "Allow reading places in your web library."
                                               : "Check reading permissions in your web library.";
    if (code == 413) return "No room in Relay. Check your library.";
    if (!didCommit || code != 204) return "Reading sync incomplete. Try again.";
    if (ui.conflict.kind) return Conflict;
    if (articleWarning) return articleWarning;
    if (received) return "This book’s place checked. Sync now checks all.";
    if (deferred) return "Some books skipped. Sync now checks all.";
    if (allowTitles && allowPlaces) return "Article titles and places up to date.";
    return allowTitles ? "Article titles up to date." : "Reading places up to date.";
  }

  template <typename Response, typename Link>
  int sync(Link& link, const RelayConfig& cfg, bool reuse) {
    requested = true;
    auto read = [&](uint8_t* p, unsigned n) { return link.read(p, n); };
    auto exchange = [&](const char* path, Response& response, const uint8_t* send = nullptr, unsigned n = 0) {
      char size[96]{};
      if (send)
        snprintf(size, sizeof(size), "Content-Type: application/octet-stream\r\nContent-Length: %u\r\n", n);
      char header[768];
      const int length = snprintf(header, sizeof(header),
                                  "%s %s HTTP/1.1\r\nHost: %s\r\nAuthorization: Bearer %s\r\n"
                                  "Accept-Encoding: identity\r\n%sConnection: keep-alive\r\n\r\n",
                                  send ? "PUT" : "GET", path, cfg.origin + 8, cfg.token, size);
      if (length < 1 || unsigned(length) >= sizeof(header)) return 0;
      if (!link.send(cfg.origin + 8, header, length, reuse) || (send && !link.write(send, n))) return 0;
      int code = response.headers(read);
      reuse = response.reusable && (code == 200 || code == 204);
      return code;
    };
    auto getPermissions = [&](uint32_t& a, uint32_t& p) {
      Response response;
      int code = exchange("/v1/reader/reading", response);
      deliveryOnly = response.deliveryOnly;
      if (deliveryOnly) return 403;
      if (code != 200) return code == 204 ? 0 : code;
      char body[96];
      if (response.length >= sizeof(body) || !read((uint8_t*)body, response.length)) return 0;
      const char* cursor = body;
      const char* end = cursor + response.length;
      auto literal = [&](const char* value) {
        auto n = strlen(value);
        if (size_t(end - cursor) < n || memcmp(cursor, value, n)) return false;
        cursor += n;
        return true;
      };
      return literal("{\"articles\":") && number(cursor, end, ',', UINT32_MAX, a) &&
                     literal("\"progress\":") && number(cursor, end, '}', UINT32_MAX, p) && cursor == end
                 ? 200
                 : 0;
    };
    auto publish = [&](const char* path, Message& msg, uint32_t current) {
      HalMemory::PsramBuffer wire;
      if (!msg.encode(cfg, current, wire)) return 0;
      Response response;
      int responseCode = exchange(path, response, wire.get(), msg.n + Overhead);
      return responseCode == 200 ? 0 : responseCode;
    };
    auto foreground = [&](Stage task) {
      stage = task;
      while (stage == task)
        if (!link.wait()) return false;
      return stage == Stage::Idle;
    };
    uint32_t a = 0, p = 0;
    int code = getPermissions(a, p);
    if (code != 200) return code;
    allowTitles = (choice.consent & State::Articles) && a;
    allowPlaces = (choice.consent & State::Progress) && p;
    missingTitles = (choice.consent & State::Articles) && !a;
    missingPlaces = (choice.consent & State::Progress) && !p;
    if (!allowTitles && !allowPlaces) return 403;
    if (allowPlaces) {
      if (!remote.begin()) return 0;
      Response response;
      code = exchange("/v1/reader/progress", response);
      if (code == 200) {
        if (response.length > MaxWire) return 0;
        auto data = HalMemory::allocatePsram(response.length);
        if (!data || !read(data.get(), response.length)) return 0;
        if (response.length >= 8 && revision(data.get()) != p) return 409;
        if (!decode(cfg, data.get(), response.length, p)) {
          problem = Invalid;
          return 0;
        }
      } else if (code != 204)
        return code;
    }
#ifdef ARDUINO
    auto scanning = millis();
#endif
    if (!foreground(Stage::Scan)) return 0;
#ifdef ARDUINO
    // A full SD pass can outlive the server's keep-alive window. Open a
    // fresh TLS connection rather than sending a PUT to a stale socket.
    if (millis() - scanning > 3000) reuse = false;
#endif
    if (allowPlaces) {
      if (!merge(p)) return 0;
      if (update) {
        Message message;
        if (!message.begin(false)) return 0;
        for (unsigned i = 0; i < remote.count; ++i) {
          auto& row = remote.at(i);
          if (!message.add(row.key, nullptr, row.place)) return 0;
        }
        code = publish("/v1/reader/progress", message, p);
        if (code != 204) return code;
      } else if (local.count) {
        // A different reader may have edited a place during the card scan.
        // The CAS above covers writes. Recheck the read-only case as well.
        uint32_t nowA = 0, nowP = 0;
        code = getPermissions(nowA, nowP);
        if (code != 200) return code;
        if (!nowP || nowP != p) return nowP ? 409 : 403;
      }
    }
    if (allowTitles) {
      memcpy(next.stamp, stamp, 32);
      next.revision = a + 1;
      if (!digest(names.data.get(), names.n, next.hash)) return 0;
      const bool ours = published.revision == a && !memcmp(published.stamp, stamp, 32);
      if (!manual &&
          ((!ours && a > 1) || (!titles.count && (!ours || memcmp(published.hash, next.hash, 32)))))
        problem = NewList;
      else if (!ours || memcmp(published.hash, next.hash, 32)) {
        code = publish("/v1/reader/articles", names, a);
        if (code != 204) return code;
        namesSaved = true;
      }
    }
    return foreground(Stage::Commit) ? 204 : 0;
  }
};
}  // namespace core
