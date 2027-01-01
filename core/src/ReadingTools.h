#pragma once
#include "ReadingHome.h"
#include "ReadingYear.h"
#include "SyncPanel.h"

namespace core {
class ReadingTools {
  enum View {
    Closed,
    Hub,
    Style,
    Chapters,
    Books,
    Articles,
    Manage,
    Archive,
    Restore,
    Remove,
    RemoveBook,
    History,
    Privacy,
    Reset,
    Downloads,
    Relay,
    SignIn,
    ReadingSync,
    AllowArticles,
    AllowPlaces,
    ReviewPlaces,
    CloudBooks,
    Share,
    ConfirmBooks,
    PickBook,
    ReviewBook,
    BackupQueue,
    ClearQueue,
    Disconnect,
    Cancel
  };
  View view = Closed, origin = Closed;
  struct StyleSettings {
    uint8_t face = 0, spacing = 1, px = 24, paused = 0;
  } setting;
  folio::Record<StyleSettings> prefs;
  struct CustomFace {
    HalMemory::PsramBuffer file, glyph;
    fb::Arena a;
    fb::TtfFont face;
    fb::FontChain chain;
    bool open(int which, fb::TtfFont* base) {
      const char* name = BookJob::faceFile(which);
      HalFile f;
      if (!base || !f.open(name, false) || f.isDirectory()) return false;
      auto n = f.fileSize64();
      if (!n || n > 200000 || !BookJob::verified(name, which == 1 ? BookJob::Face1 : BookJob::Face2, n))
        return false;
      file = HalMemory::allocatePsram(n);
      glyph = HalMemory::allocatePsram(160 * 1024);
      if (!file || !glyph || f.read(file.get(), n) != int(n)) return false;
      a.init(glyph.get(), 160 * 1024);
      return face.init(file.get(), n, a) && chain.add(&face) && chain.add(base);
    }
  };
  std::unique_ptr<CustomFace> custom;
  fb::TtfFont* base = nullptr;
  HalMemory::PsramBuffer selected;
  unsigned pending = 0;
  char pendingTitle[80]{};
  int row = 0, total = 0, marked = 0;
  unsigned removalVersion = 0;
  bool fromArticleList = false;
  int64_t archiveTime = 0;
  static constexpr int PreviewRows = 5;
  ReadingPeriod period;
  folio::Record<uint8_t> rangePrefs;
  uint8_t savedRange = ReadingPeriod::Year;
  bool canClear() const { return period.range == ReadingPeriod::Year && ReadingPeriod::valid(period.focus); }
  DeviceInfo now{};
  const char* notice = nullptr;
  bool inlineStyle = false;
  ReadingHome& home;
  Library& lib;
  SyncPanel& sync;
  static constexpr const char* menu[] = {"Sync selected items", "Downloads",       "Folio Relay",
                                         "Reading style",       "Manage articles", "Remove books",
                                         "Reading history"};
  enum RelayRow { Check, Pause, Unlink, Link, Places, Copies, Skip };
  RelayRow relayRow(int i) const {
    static constexpr RelayRow current[] = {Check, Copies, Places, Pause, Link, Unlink, Skip};
    if (sync.deliveryOnly) return i == 4 ? Skip : RelayRow(i);
    return sync.bookSync.remote.revision ? current[i] : RelayRow(i);
  }
  void show(View v) {
    view = v;
    row = 0;
    notice = nullptr;
    sync.downloadsVisible = hub();
  }
  void signIn() {
    if (!sync.linked) {
      show(Closed);
      sync.startRelaySetup(true);
      return;
    }
    show(SignIn);
    sync.activation.show(Activation::Joining);
    sync.action = SyncPanel::Action::SignIn;
  }
  int leading() const { return setting.spacing == 0 ? 108 : setting.spacing == 1 ? 118 : 142; }
  bool apply(bool change) {
    if (change) {
      std::unique_ptr<CustomFace> candidate;
      if (setting.face) {
        candidate = std::make_unique<CustomFace>();
        if (!candidate->open(setting.face, base)) return false;
      }
      custom = std::move(candidate);
    }
    auto* f = custom ? &custom->chain : nullptr;
    lib.style(f, leading());
    home.inbox.style(f, setting.px, leading());
    return true;
  }
  void choose(bool books) {
    if (!books) home.inbox.open(Inbox::List::Articles);
    total = books ? lib.count() : home.inbox.listed();
    removalVersion = books ? lib.version() : Inbox::version();
    marked = 0;
    if (!total) {
      notice = books ? "No books on this card." : "No saved articles.";
      return;
    }
    selected = HalMemory::allocatePsram(total);
    if (!selected) {
      notice = "Not enough space. Try after waking.";
      return;
    }
    memset(selected.get(), 0, total);
    show(books ? Books : Articles);
  }
  void styleKey(Key k, fb::FontChain& text, fb::FontChain& body) {
    bool article = home.inbox.proseOpen(), book = lib.current();
    if (k == Key::Back) {
      show(inlineStyle ? Closed : Hub);
      return;
    }
    if (k != Key::Open) {
      row = move(row, book && lib.current()->epub() ? 5 : article ? 4 : 3, k);
      return;
    }
    if (row == 3 && book && lib.current()->epub()) {
      removalVersion = lib.version();
      pending = lib.selection();
      show(RemoveBook);
      return;
    }
    if (row == 4 && book && lib.current()->epub()) {
      show(Chapters);
      row = lib.chapterMenu();
      return;
    }
    if (row == 3) {
      show(Closed);
      home.inbox.key(k, body, display);
      return;
    }
    auto old = setting;
    notice = nullptr;
    int size = book ? int(lib.current()->position().size) : setting.px;
    if (row == 0) {
      size = size < 24 ? (book ? 25 : 24) : size < 30 ? 30 : 20;
      if (!book) setting.px = size;
    }
    if (row == 1) setting.spacing = (setting.spacing + 1) % 3;
    if (row == 2) {
      do setting.face = (setting.face + 1) % 3;
      while (setting.face && !Storage.exists(BookJob::faceFile(setting.face)));
      if (setting.face == old.face) {
        notice = "Send a font from Discover on Android.";
        return;
      }
    }
    if (!apply(row == 2)) {
      setting = old;
      notice = "Font unavailable. Try downloading again.";
      return;
    }
    if (!prefs.save(setting)) notice = "Could not save settings.";
    if (book && !lib.reflow(text, size)) notice = "Not enough space to resize.";
    if (article) home.inbox.reflow(body);
  }
  // Only the article delete action needs to enter the inbox confirmation.

  SleepArt& display;

 public:
  ReadingYear history;
  ReadingTools(ReadingHome& h, Library& l, SyncPanel& s, SleepArt& d)
      : home(h), lib(l), sync(s), display(d) {}
  void begin(fb::TtfFont& f) {
    base = &f;
    if (!rangePrefs.load("read_range", 1, savedRange) || savedRange > ReadingPeriod::Year)
      savedRange = ReadingPeriod::Year;
    period.range = ReadingPeriod::Range(savedRange);
    if (!prefs.load("read_style", 1, setting) || setting.spacing > 2 || setting.face > 2 ||
        (setting.px != 20 && setting.px != 24 && setting.px != 30))
      setting = {};
    if (!apply(true)) {
      setting.face = 0;
      apply(true);
    }
  }
  void saveRange() {
    if (savedRange != period.range && rangePrefs.save(period.range)) savedRange = period.range;
  }
  bool active() const { return view != Closed; }
  bool hub() const { return view == Hub || view == Downloads || view == Relay || view == ReadingSync; }
  bool relayFromMenu = false;
  void openRelay(bool fromMenu = false) {
    relayFromMenu = fromMenu;
    show(Relay);
  }
  void manageArticles(bool direct) {
    fromArticleList = direct;
    home.inbox.open(Inbox::List::Articles);
    removalVersion = Inbox::version();
    show(Manage);
  }
  void date(const DeviceInfo& d) {
    if (d.valid()) now = d;
    else now.utc = 0;
  }
  void open(bool inside = false) {
    inlineStyle = inside;
    show(inside ? Style : Hub);
  }
  void record(Key k) {
    if (setting.paused || active()) return;
    bool close = k == Key::Back || k == Key::Power;
    if (!close && k != Key::Right && k != Key::Down) return;
    auto& i = home.inbox;
    if (i.proseOpen()) {
      bool last = i.lastPage();
      if (!close || last) history.record(now, true, i.id(), 0, i.anchor(), i.nextAnchor(), last, i.content());
    } else if (auto* r = lib.current()) {
      auto p = r->position();
      bool last = p.page + 1 == r->count() && p.spine + 1 == r->chapters();
      if (!close || last) history.record(now, false, lib.id(), p.spine, r->anchor(), r->nextAnchor(), last);
    }
    if (close) history.flush();
  }
  void key(Key k, fb::FontChain& text, fb::FontChain& body) {
    auto& d = sync.downloads;
    using Action = SyncPanel::Action;
    if (view == CloudBooks) {
      if (k == Key::Back || !sync.catalogue.count) {
        sync.catalogue.reset();
        return show(Share);
      }
      if (k == Key::Open) {
        strcpy(sync.chosenBook, sync.catalogue.at(row).id);
        sync.action = Action::ChooseRelay;
        show(Relay);
      } else if (k == Key::Up || k == Key::Down)
        row = std::clamp(row + 5 * direction(k), 0, sync.catalogue.count - 1);
      else row = move(row, sync.catalogue.count, k);
      return;
    }
    if (view == ConfirmBooks) {
      if (k == Key::Back || sync.deliveryOnly) return show(Share);
      if (k == Key::Open && !sync.relayBusy) {
        sync.action = Action::SetBookSync;
        show(Relay);
      }
      return;
    }
    if (view == Share && sync.bookSync.remote.revision) {
      auto& setting = sync.bookSync;
      if (k == Key::Back || sync.deliveryOnly) return show(Relay);
      notice = nullptr;
      if (k != Key::Open) {
        row = move(row, 5 + int(sync.backups.count > 0), k);
        return;
      }
      if (sync.relayBusy) {
        notice = "Wait for the current sync.";
        return;
      }
      if (row < 3) {
        sync.bookChoice = row == 0 ? BookMode::All : row == 1 ? BookMode::Selected : BookMode::Off;
        if (sync.bookChoice > setting.remote.ceiling) {
          notice = "Allow this in your web library under Devices, then use Check now.";
          return;
        }
        if (sync.bookChoice != BookMode::Off) return show(ConfirmBooks);
        sync.action = Action::SetBookSync;
        return show(Relay);
      }
      if (row == 5 && sync.backups.count) return show(BackupQueue);
      if (setting.effective() < BookMode::Selected) {
        notice = "Choose All books or Selected books first.";
        return;
      }
      if (row == 3) {
        if (!lib.count()) {
          notice = "No books on the card.";
          return;
        }
        show(PickBook);
        row = lib.selection();
      } else {
        sync.action = Action::BrowseRelay;
        show(Relay);
      }
      return;
    }
    if (view == Share) {
      if (k == Key::Back) return show(Relay);
      if (k != Key::Open) {
        row = move(row, 3 + int(sync.sharingTitles) + int(sync.backups.count > 0), k);
        return;
      }
      if (row >= 3 && sync.backups.count && row == 3 + int(sync.sharingTitles)) return show(BackupQueue);
      if (row == 1) {
        if (!lib.count()) {
          notice = "No books on the card.";
          return;
        }
        show(PickBook);
        row = lib.selection();
      } else {
        sync.action = row == 2 ? Action::BrowseRelay : row == 3 ? Action::StopTitles : Action::ShareTitles;
        show(Relay);
      }
      return;
    }
    if (view == PickBook) {
      if (k == Key::Back || !lib.count()) return show(Share);
      if (k != Key::Open) {
        row = move(row, lib.count(), k);
        return;
      }
      if (row >= lib.count()) return show(Share);
      const char* ext = strrchr(lib.path(row), '.');
      if (!ext || strcasecmp(ext, ".epub")) {
        notice = "Only EPUBs can be backed up.";
        return;
      }
      BookFile candidate;
      if (!candidate.open(lib.path(row)) || candidate.size() > BookJob::Max) {
        notice = "Choose a readable EPUB up to 16 MiB.";
        return;
      }
      sync.backupBytes = candidate.size();
      snprintf(sync.backupPath, sizeof(sync.backupPath), "%s", lib.path(row));
      snprintf(sync.backupTitle, sizeof(sync.backupTitle), "%s", lib.name(row));
      show(ReviewBook);
      return;
    }
    if (view == ReviewBook) {
      if (k == Key::Back) return show(Share);
      if (k == Key::Open) {
        sync.action = row ? Action::QueueBook : Action::BackupBook;
        show(Relay);
      } else row = move(row, 2, k);
      return;
    }
    if (view == BackupQueue) {
      if (k == Key::Back || !sync.backups.count) return show(Share);
      if (k == Key::Open) {
        if (row) return show(ClearQueue);
        sync.action = Action::DropBackup;
        show(Relay);
      } else row = move(row, 2, k);
      return;
    }
    if (view == ClearQueue) {
      if (k == Key::Back) return show(BackupQueue);
      if (k == Key::Open) {
        sync.action = Action::ClearBackups;
        show(Relay);
      }
      return;
    }
    if (view == Disconnect) {
      if (k == Key::Back || k == Key::Open) show(Relay);
      if (k == Key::Open) sync.action = Action::RelayForget;
      return;
    }
    auto& reading = sync.reading;
    if (sync.deliveryOnly && (view == ReadingSync || view == AllowArticles || view == AllowPlaces ||
                              view == ReviewPlaces || view == Share))
      return show(Relay);
    if (view == AllowArticles || view == AllowPlaces) {
      if (k == Key::Open && !sync.relayBusy)
        sync.action = view == AllowArticles ? Action::ToggleArticles : Action::TogglePlaces;
      if (k == Key::Open || k == Key::Back) show(ReadingSync);
      return;
    }
    if (view == ReviewPlaces) {
      if (k == Key::Back || !reading.conflict.kind) return show(ReadingSync);
      if (k != Key::Open)
        row = move(row, 3, k);
      else {
        if (row && !sync.relayBusy) {
          reading.conflict.decision = row == 1 ? ReadingState::Classic : ReadingState::Relay;
          sync.action = Action::SyncReading;
        }
        show(ReadingSync);
      }
      return;
    }
    if (view == ReadingSync) {
      if (k == Key::Back) return show(Relay);
      if (k != Key::Open)
        row = move(row, 3 + int(reading.conflict.kind != 0), k);
      else if (!sync.relayBusy) {
        if (row == 0) {
          if (reading.consent & ReadingState::Articles)
            sync.action = Action::ToggleArticles;
          else
            show(AllowArticles);
        } else if (row == 1) {
          if (reading.consent & ReadingState::Progress)
            sync.action = Action::TogglePlaces;
          else
            show(AllowPlaces);
        } else if (row == 2) {
          if (reading.consent)
            sync.action = Action::SyncReading;
          else
            reading.result = "Choose what to sync first.";
        } else if (reading.conflict.kind)
          show(ReviewPlaces);
      }
      return;
    }
    if (view == SignIn) {
      const auto& login = sync.activation;
      if (login.phase == Activation::Closing) return;
      if (login.phase == Activation::Error && k == Key::Open) return signIn();
      if (login.phase == Activation::Error || login.phase == Activation::Linked ||
          login.phase == Activation::Off) {
        if (k == Key::Back || k == Key::Open) {
          sync.activation.show(Activation::Off);
          show(Relay);
        }
      } else if (k == Key::Back) sync.action = Action::SignInCancel;
      else if (k == Key::Open && login.phase == Activation::Review && login.displayed)
        sync.action = Action::SignInApprove;
      return;
    }
    if (view == Relay) {
      if (sync.backups.checking) {
        if (k == Key::Back) sync.action = Action::CancelCheck;
        return;
      }
      if (k == Key::Back) return show(relayFromMenu ? Closed : Hub);
      if (!sync.hasRelay()) {
        if (k != Key::Open) row = move(row, 2, k);
        else if (!row) signIn();
        else {
          show(Closed);
          sync.startRelaySetup();
        }
        return;
      }
      if (k != Key::Open) {
        row = move(row, (sync.deliveryOnly ? 4 : 6) + int(sync.relayCanSkip), k);
        return;
      }
      switch (relayRow(row)) {
        case Check: sync.action = Action::RelayNow; break;
        case Pause: sync.action = Action::RelayPause; break;
        case Unlink: show(Disconnect); break;
        case Link: signIn(); break;
        case Skip: if (sync.relayCanSkip) sync.action = Action::RelayNext; break;
        case Places: show(ReadingSync); break;
        case Copies: show(Share); break;
      }
      return;
    }
    if (view == Style) return styleKey(k, text, body);
    if (view == Chapters) {
      auto* r = lib.current();
      if (!r || k == Key::Back) {
        show(Closed);
        return;
      }
      notice = nullptr;
      if (k == Key::Open) {
        if (lib.jump(row)) show(Closed);
        else notice = "Could not open this chapter.";
      } else if (k == Key::Up || k == Key::Down)
        row = std::clamp(row + 7 * direction(k), 0, r->sections() - 1);
      else row = move(row, r->sections(), k);
      return;
    }
    if (view == RemoveBook) {
      if (k == Key::Back || (k == Key::Open && row == 0)) return show(Style);
      if (k != Key::Open) {
        row = move(row, 2, k);
        return;
      }
      if (!lib.current() || removalVersion != lib.version() || pending != unsigned(lib.selection()) ||
          sync.relayBusy || d.busy()) {
        show(lib.current() ? Style : Hub);
        notice = "Book kept. Finish syncing and try again.";
        return;
      }
      lib.close();
      bool ok = lib.erase(int(pending));
      home.rescan(lib);
      if (ok) show(Closed);
      else {
        show(Hub);
        notice = "Could not remove book. Check the card.";
      }
      return;
    }
    auto& inbox = home.inbox;
    if ((view == Manage || view == Articles || view == Archive || view == Restore ||
         (view == Remove && origin == Articles)) &&
        (Inbox::version() != removalVersion || sync.receiving || sync.relayBusy || d.busy() ||
         !inbox.articleList())) {
      selected.reset();
      inbox.open(Inbox::List::Articles);
      show(fromArticleList ? Closed : Hub);
      notice = "Sync changed. Review articles again.";
      return;
    }
    if (view == Manage) {
      if (k == Key::Back) return show(fromArticleList ? Closed : Hub);
      if (k != Key::Open) {
        row = move(row, 3, k);
        notice = nullptr;
        return;
      }
      if (!inbox.complete()) {
        notice = "Check the card. No changes made.";
        return;
      }
      if (row == 2) return choose(false);
      if (row == 1) {
        marked = inbox.archivedCount();
        if (marked) show(Restore);
        else notice = "No archived articles.";
        return;
      }
      archiveTime = now.utc;
      if (!WallClock::stamp(archiveTime)) {
        notice = "Sync the clock first. No changes made.";
        return;
      }
      marked = 0;
      for (int i = 0; i < inbox.listed(); ++i)
        if (inbox.archiveCandidate(i, archiveTime)) ++marked;
      if (marked) show(Archive);
      else notice = "No eligible articles older than 7 days.";
      return;
    }
    if (view == Archive || view == Restore) {
      if (k == Key::Back) return show(Manage);
      if (k != Key::Open) {
        row = move(row, (marked + PreviewRows - 1) / PreviewRows, k);
        return;
      }
      const bool restore = view == Restore;
      // The confirmation applies only to the preview. A changed clock
      // cannot expand the selection or archive newer articles.
      const bool ok = (restore || (WallClock::stamp(now.utc) && now.utc >= archiveTime)) &&
                      inbox.updateArchive(archiveTime, restore ? 0 : marked);
      manageArticles(fromArticleList);
      notice = !ok ? "Check the card and review Articles."
               : restore ? "Restored to Articles on this Classic."
                         : "Archived on this Classic.";
      return;
    }
    if ((view == Books || (view == Remove && origin == Books)) &&
        (lib.version() != removalVersion || sync.relayBusy || d.busy())) {
      selected.reset();
      show(Hub);
      notice = "Library changed. Review the books again.";
      return;
    }
    if (view == Books || view == Articles) {
      if (k == Key::Back) {
        selected.reset();
        show(view == Books ? Hub : Manage);
        return;
      }
      if (k != Key::Open) {
        row = move(row, total + 2, k);
        return;
      }
      if (row == 0) {
        if (!marked) {
          notice = "Mark at least one item.";
          return;
        }
        origin = view;
        show(Remove);
      } else if (row == 1) {
        marked = marked == total ? 0 : total;
        memset(selected.get(), marked ? 1 : 0, total);
        notice = nullptr;
      } else {
        auto& s = selected[row - 2];
        s = !s;
        marked += s ? 1 : -1;
        notice = nullptr;
      }
      return;
    }
    if (view == Remove) {
      if (k == Key::Back) show(origin);
      else if (k == Key::Open) {
        int failures = 0;
        for (int i = total - 1; i >= 0; --i)
          if (selected[i] && !(origin == Books ? lib.erase(i) : home.inbox.erase(i))) failures++;
        selected.reset();
        home.rescan(lib);
        if (origin == Articles) manageArticles(fromArticleList);
        else {
          home.inbox.refresh();
          show(Hub);
        }
        notice = failures ? "Some copies remain. Check the card." : "Removed from this Classic.";
      }
      return;
    }
    if (view == Reset) {
      if (k == Key::Back) show(Privacy);
      else if (k == Key::Open) {
        bool ok = canClear() && history.clear(period.focus.year);
        show(Privacy);
        notice = ok ? "Cleared this year." : "Could not clear the year.";
      }
      return;
    }
    if (view == Cancel) {
      if (k == Key::Back) show(Downloads);
      else if (k == Key::Open) {
        bool ok = pending && pending == d.ticket(total) && d.clear(total);
        show(Downloads);
        if (!ok) notice = "Already downloading or saved.";
      }
      return;
    }
    if (k == Key::Back) {
      if (view == History) saveRange();
      show(view == Hub ? Closed : view == Privacy ? History : Hub);
      return;
    }
    if (view == History) {
      if (k == Key::Open) show(Privacy);
      else period.navigate(k, now);
      return;
    }
    if (k != Key::Open) {
      row = move(row, view == Downloads ? 1 + d.count() : view == Privacy ? (canClear() ? 2 : 1) : 7, k);
      return;
    }
    if (view == Privacy) {
      if (row) show(Reset);
      else {
        setting.paused = !setting.paused;
        if (!prefs.save(setting)) {
          setting.paused = !setting.paused;
          notice = "Could not save.";
        } else show(History);
      }
      return;
    }
    if (view == Downloads) {
      if (row) {
        total = row - 1;
        pending = d.ticket(total);
        if (!pending) {
          show(Downloads);
          return;
        }
        strcpy(pendingTitle, d.title(total));
        show(Cancel);
      } else {
        d.retry();
        if (sync.relayEnabled()) sync.collect = true;
        notice = sync.relayEnabled() ? nullptr : sync.linked ? "Retry requested." : SyncPanel::WifiHelp;
      }
      return;
    }
    switch (row) {
      case 0:
        sync.collect = true;
        notice = sync.relayEnabled()                       ? nullptr
                 : !sync.nearby || sync.plan.mode() == 'O' ? "Enable On wake and phone updates first."
                                                           : "Checking for your paired phone.";
        break;
      case 1: show(Downloads); break;
      case 2: openRelay(); break;
      case 3:
        inlineStyle = false;
        show(Style);
        break;
      case 4: manageArticles(false); break;
      case 5: choose(true); break;
      case 6:
        history.flush();
        period.focus = now;
        show(History);
        break;
    }
  }
  void paint(Canvas& c) {
    char label[164];
    auto& d = sync.downloads;
    const char* help = nullptr;
    if (view == Manage) {
      pageTitle(c, "Manage articles");
      auto& box = home.inbox;
      snprintf(label, sizeof(label), "%d in Articles    ·    %d archived", box.listed(), box.archivedCount());
      c.text(24, 201, 22, label);
      c.item(240, "Archive older than 7 days", !row, 75);
      c.item(327, "Restore archived articles", row == 1, 75);
      c.item(414, "Delete selected articles…", row == 2, 75);
      c.text(24, 546, 21, row == 0
            ? "Uses the saved date. Keeps your current article, older-format clips and items with unknown dates."
            : row == 1 ? "Bring back all archived articles with their reading places. Only this Classic changes."
                       : "Free card space by deleting files. Your phone and Relay copies stay.", 432, 4);
      c.text(24, 709, 19, notice ? notice : "Review the list before making changes.", 432);
      c.hints("Choose", "Back");
      return;
    }
    if (view == Archive || view == Restore) {
      const bool restore = view == Restore;
      pageTitle(c, restore ? "Restore articles?" : "Archive articles?");
      snprintf(label, sizeof(label), "%d %s    ·    This Classic only", marked, marked == 1 ? "article" : "articles");
      c.text(24, 199, 23, label, 432, 1, true);
      c.text(24, 247, 20, restore ? "Return these articles to your reading list with their saved places."
          : "Saved over 7 days ago, including unread. You can restore them here. Files stay on the card.", 432, 4);
      auto& box = home.inbox;
      int skip = row * PreviewRows, y = 352;
      for (int i = 0; i < (restore ? box.archivedCount() : box.listed()) && y < 646; ++i) {
        if (!restore && !box.archiveCandidate(i, archiveTime)) continue;
        if (skip) { --skip; continue; }
        c.rule(y);
        c.text(32, y + 39, 22, restore ? box.archivedItem(i).title : box.listedItem(i).title, 416);
        y += 60;
      }
      snprintf(label, sizeof(label), "Review    %d / %d", row + 1, (marked + PreviewRows - 1) / PreviewRows);
      c.text(24, 710, 19, label);
      c.hints(restore ? "Restore" : "Archive", "Cancel", marked > PreviewRows ? "Prev" : nullptr,
              marked > PreviewRows ? "Next" : nullptr);
      return;
    }
    if (view == Chapters && lib.current()) {
      const auto* r = lib.current();
      pageTitle(c, "Chapters");
      int first = row / 7 * 7;
      int current = r->currentSection();
      for (int i = first; i < std::min(first + 7, r->sections()); i++) {
        auto h = r->heading(i);
        const int x = 58 + (h.entry ? std::min(int(h.entry->depth), 3) * 15 : 0);
        const int y = 160 + 72 * (i - first);
        snprintf(label, sizeof(label), "Section %d", i + 1);
        const char* title = h.entry && h.entry->title && *h.entry->title ? h.entry->title : label;
        if (i == current) c.box(37, y + 30, 10, 10);
        if (i == row) c.outline(24, y, 432, 70);
        c.text(x, y + 43, 23, title, 438 - x, 1, i == row);
      }
      snprintf(label, sizeof(label), "%d / %d    ·    Side keys jump 7", row + 1, r->sections());
      c.text(24, 711, 20, notice ? notice : label);
      c.hints("Jump", "Book", "Prev", "Next");
      return;
    }
    if (view == History) {
      history.paint(c, period, setting.paused);
      return;
    }
    if (view == RemoveBook) {
      pageTitle(c, "Remove from device?");
      if (lib.current()) c.text(24, 212, 25, lib.name(lib.selection()), 432, 3, true);
      c.text(24, 340, 22, "Removes this file from the Classic. Any copy already in Relay or on your phone stays there.", 432, 4);
      c.text(24, 476, 20, "Make sure you have another copy. This cannot be undone.", 432, 3);
      c.item(572, "Keep book", row == 0, 62);
      c.item(645, "Remove from device", row == 1, 62);
      c.hints("Select", "Cancel");
      return;
    }
    if (view == Remove || view == Reset || view == Cancel) {
      pageTitle(c, view == Reset ? "Clear year?" : view == Cancel ? "Cancel request?" : "Delete copies?");
      if (view == Remove)
        snprintf(label, sizeof(label), "Delete %d selected %s from this card?", marked,
                 origin == Books ? (marked == 1 ? "book file" : "book files")
                                 : (marked == 1 ? "article" : "articles"));
      else if (view == Reset)
        snprintf(label, sizeof(label), "Clear all local reading counts for %d?", period.focus.year);
      else snprintf(label, sizeof(label), "Remove this pending download? %s", pendingTitle);
      c.text(24, 235, 28, label, 432, 4, true);
      c.text(24, 452, 23,
             view == Reset ? "This cannot be undone. Your books and articles stay on the "
                             "card."
                           : "Only removes files from this card. Any Relay and phone copies stay. This cannot be undone.",
             432, 4);
      c.hints(view == Reset ? "Clear" : view == Cancel ? "Remove" : "Delete", "Cancel", nullptr, nullptr);
      return;
    }
    if (sync.showCatalogue) {
      sync.showCatalogue = false;
      if (view == Relay && sync.catalogue.count) show(CloudBooks);
      else sync.catalogue.reset();
    }
    if (view == CloudBooks) {
      pageTitle(c, "In Relay");
      if (!sync.catalogue.count) {
        show(Relay);
        return;
      }
      int first = row / 5 * 5;
      for (int i = first; i < std::min(sync.catalogue.count, first + 5); i++) {
        const auto& book = sync.catalogue.at(i);
        const int y = 170 + (i - first) * 91;
        if (i == row) c.outline(24, y, 432, 84);
        c.text(36, y + 31, 22, book.title, 404, 1, true);
        c.text(36, y + 62, 18, book.author[0] ? book.author : "EPUB", 404, 1);
      }
      snprintf(label, sizeof(label), "%d / %d    ·    Side keys turn pages", row + 1, sync.catalogue.count);
      c.text(24, 675, 19, label, 432, 1);
      c.hints("Get", "Back");
      return;
    }
    if (view == ConfirmBooks) {
      bool all = sync.bookChoice == BookMode::All;
      pageTitle(c, all ? "Sync all books?" : "Select books?");
      c.text(24, 204, 25, all ? "Keep a copy in Relay" : "Choose what to copy", 432, 1, true);
      c.text(24, 257, 22,
             all ? "Share the title list and copy current and future EPUBs to your library over Wi-Fi."
                 : "Share the title list. Only books you choose or already queued will be copied to Relay.",
             432, 4);
      c.text(24, 409, 21,
             all ? "New books in Relay arrive on wake over Wi-Fi. Reading places have their own switch in Reading sync."
                 : "Books stay on this card. Choose Browse Relay for downloads.", 432, 4);
      c.text(24, 558, 19, "Encrypted EPUBs up to 16 MiB each. Only share books you can copy.", 432, 3);
      c.hints("Confirm", "Cancel", nullptr, nullptr);
      return;
    }
    if (view == Share && sync.bookSync.remote.revision) {
      pageTitle(c, "Book sync");
      const auto& setting = sync.bookSync;
      snprintf(label, sizeof(label), "%s%s", setting.needsReview() ? "Requested   ·   " : "This reader   ·   ",
               setting.needsReview() ? modeLabel(setting.remote.mode) : setting.label());
      c.text(24, 192, 23, label, 432, 1, true);
      const char* options[] = {"All books", "Selected books", "Off", "Choose a book…", "Browse Relay", "Backup queue"};
      if (row >= 5 + int(sync.backups.count > 0)) row = 0;
      for (int i = 0; i < 5 + int(sync.backups.count > 0); ++i) {
        if (i == 3) c.rule(408);
        c.item(216 + 60 * i + (i >= 3 ? 18 : 0), options[i], row == i, 54);
      }
      c.text(24, 628, 20,
             notice ? notice
             : row == 0 && setting.remote.ceiling < BookMode::All ? "Allow All books in Devices on the web, then use Check now."
             : row == 0 && setting.needsReview() && setting.remote.mode == BookMode::All
                 ? "Press Select, then Confirm to copy all supported EPUBs to Relay."
             : row == 0 ? "Copy EPUBs to Relay. New Relay books arrive over Wi-Fi unless marked Cloud only."
             : row == 1 ? "Share titles. Only copy EPUBs you pick."
             : row == 2 ? "Stop book uploads. Keep existing copies and receive books you send."
             : row == 3 ? "Pick a single EPUB to save in Relay."
             : row == 4 ? "Download a book to read offline."
                        : "Review or remove queued books.", 432, 4);
      c.hints("Select", "Back");
      return;
    }
    if (view == Share) {
      pageTitle(c, "Share books");
      c.text(24, 195, 23, sync.sharingTitles ? "Title updates on" : "Title updates off", 432, 1, true);
      c.text(24, 236, 20, "Allow sharing in your web library. Only books you choose can be backed up.", 432, 3);
      c.item(333, sync.sharingTitles ? "Update shared titles" : "Share titles on sync", row == 0, 60);
      c.item(401, "Back up a book…", row == 1, 60);
      c.item(469, "Browse Relay", row == 2, 60);
      if (sync.sharingTitles) c.item(537, "Stop sharing titles", row == 3, 60);
      if (sync.backups.count) {
        snprintf(label, sizeof(label), "Backup queue   ·   %u%s", sync.backups.count,
                 sync.backups.paused ? " paused" : "");
        c.item(sync.sharingTitles ? 605 : 537, label, row == 3 + int(sync.sharingTitles), 60);
      }
      c.text(24, 693, 19,
             notice     ? notice
             : row > 2 && sync.backups.count && row == 3 + int(sync.sharingTitles)
                 ? "Review or remove queued books."
             : row == 2 ? "Choose from books kept in Relay."
             : row == 1 ? "Keep one EPUB in your linked Relay library."
                        : "Share book titles and recent order.",
             432, 2);
      c.hints("Select", "Back");
      return;
    }
    if (view == PickBook) {
      pageTitle(c, "Back up a book");
      int first = row / 6 * 6;
      for (int i = first; i < lib.count() && i < first + 6; i++)
        c.item(183 + 73 * (i - first), lib.name(i), row == i, 66);
      snprintf(label, sizeof(label), "%d / %d    ·    EPUBs up to 16 MiB", row + 1, lib.count());
      c.text(24, 671, 19, notice ? notice : label, 432, 2);
      c.hints("Review", "Back");
      return;
    }
    if (view == ReviewBook) {
      pageTitle(c, "Keep in Relay?");
      c.text(24, 186, 25, sync.backupTitle, 432, 3, true);
      snprintf(label, sizeof(label), "1 encrypted EPUB   ·   %u KiB needed",
               (SyncPanel::BackupStatus::cost(sync.backupBytes) + 1023) / 1024);
      c.text(24, 309, 20, label, 432, 2);
      c.item(392, "Back up now", row == 0, 62);
      c.item(462, "Queue for Wi-Fi", row == 1, 62);
      c.text(24, 557, 20,
             !row ? "Keep a copy over Wi-Fi now. Your book stays on the card."
             : sync.relayPaused ? "Resume Relay first. Deliveries come before backups."
             : sync.plan.automatic ? "On wake, Folio backs up one book if no deliveries are waiting."
                                   : "Use Check now. Folio backs up one book if no deliveries are waiting.",
             432, 4);
      c.text(24, 682, 19, "Only share books you have permission to copy.", 432, 2);
      c.hints(row ? "Queue" : "Keep", "Cancel");
      return;
    }
    if (view == BackupQueue) {
      pageTitle(c, "Backup queue");
      const auto& q = sync.backups;
      snprintf(label, sizeof(label), "%u of %u queued   ·   %u KiB needed", q.count, q.Max, (q.bytes + 1023) / 1024);
      c.text(24, 186, 21, label, 432, 1, true);
      c.text(24, 232, 20, q.paused ? q.paused
                          : sync.relayPaused ? "Resume Relay to continue backups."
                          : sync.plan.automatic ? "One per wake. Incoming deliveries go first."
                                                : "Use Check now. Incoming deliveries go first.", 432, 2);
      for (unsigned i = 0; i < q.count; ++i)
        c.text(24, 313 + 54 * i, 22, q.titles[i], 432, 1, i == 0);
      c.item(534, "Remove first from queue", row == 0, 60);
      c.item(602, "Clear queue…", row == 1, 60);
      c.text(24, 688, 19, "Saved copies stay on the card and in Relay.", 432, 2);
      c.hints("Select", "Back");
      return;
    }
    if (view == ClearQueue) {
      pageTitle(c, "Clear backup queue?");
      c.text(24, 230, 23, "Cancel all waiting backups? Your saved books stay on the card and in Relay.", 432, 4);
      c.hints("Clear", "Cancel", nullptr, nullptr);
      return;
    }
    if (view == Disconnect) {
      pageTitle(c, "Disconnect Relay?");
      c.text(24, 219, 26,
             sync.relayStored ? "Forget this reader’s Relay key and pause delivery?"
                              : "Pause delivery from the card?",
             432, 3, true);
      c.text(24, 373, 22,
             sync.relayCard ? "With the power off, remove /Folio/relay.json from the card "
                              "to finish."
                            : "To revoke access, rotate tokens on your Relay server.",
             432, 4);
      c.text(24, 559, 21, "Books, articles, saved Wi-Fi and paired phones stay on this reader.", 432, 4);
      c.hints("Confirm", "Cancel", nullptr, nullptr);
      return;
    }
    auto& reading = sync.reading;
    if (sync.deliveryOnly && (view == ReadingSync || view == AllowArticles || view == AllowPlaces ||
                              view == ReviewPlaces || view == Share))
      show(Relay);
    if (view == AllowArticles || view == AllowPlaces) {
      const bool titles = view == AllowArticles;
      pageTitle(c, titles ? "Share article titles?" : "Sync reading places?");
      c.text(24, 202, 25,
             titles ? "Replace the article list in Relay with titles from this card."
                    : "Resume the same EPUBs and articles on linked devices.",
             432, 4, true);
      c.text(24, 350, 22,
             titles ? "The encrypted list includes titles and content IDs. It leaves out article text, "
                      "images and reading places."
                    : "Shares encrypted content IDs and positions. If two devices moved, you choose which "
                      "place to keep.",
             432, 5);
      c.text(24, 542, 21,
             "In your web library, open Devices, select your reader and allow sharing. Choose Sync now on this reader.",
             432, 6);
      c.hints("Allow", "Cancel", nullptr, nullptr);
      return;
    }
    if (view == ReviewPlaces && !reading.conflict.kind) show(ReadingSync);
    if (view == ReviewPlaces) {
      auto& item = reading.conflict;
      pageTitle(c, "Two saved places");
      c.text(24, 200, 25, item.title, 432, 3, true);
      auto line = [&](int y, const char* name, const ReadingPlace& p) {
        if (item.kind == 'B')
          snprintf(label, sizeof(label), "%s    Section %u  ·  Char %lu", name, unsigned(p.section),
                   (unsigned long)p.anchor);
        else
          snprintf(label, sizeof(label), "%s    %u%% through", name,
                   item.extent ? unsigned(uint64_t(p.anchor) * 100 / item.extent) : 0);
        c.text(24, y, 22, label);
      };
      line(340, "Classic", item.local);
      line(390, "Relay", item.remote);
      c.item(440, "Decide later", row == 0, 62);
      c.item(510, "Keep Classic place", row == 1, 62);
      c.item(580, "Use Relay place", row == 2, 62);
      c.text(24, 684, 19, "Choosing one updates both copies over Wi-Fi.", 432, 2);
      c.hints("Select", "Back");
      return;
    }
    if (view == ReadingSync) {
      pageTitle(c, "Reading sync");
      if (!reading.conflict.kind && row > 2) row = 0;
      const bool titles = reading.consent & ReadingState::Articles;
      const bool places = reading.consent & ReadingState::Progress;
      c.text(24, 198, 23,
             sync.relayBusy && sync.relayResult ? sync.relayResult
             : reading.result                   ? reading.result
                                                : "Choose what to share, then allow it in your web library.",
             432, 3);
      c.item(302, titles ? "Article titles    ·    On" : "Article titles    ·    Off", !row, 62);
      c.item(372, places ? "Reading places    ·    On" : "Reading places    ·    Off", row == 1, 62);
      c.item(442, "Sync now", row == 2, 62);
      if (reading.conflict.kind) c.item(512, "Review changes", row == 3, 62);
      if (places && *reading.checked) {
        snprintf(label, sizeof(label), "Last full check   %s", reading.checked);
        c.text(24, 601, 18, label, 432);
      }
      c.text(24, 630, 20,
             row == 0   ? "Share the article list from this card. Text and images stay on the reader."
             : row == 1 ? "Resume on web, Android and Classic. Close your book before syncing over Wi-Fi."
             : row == 2 && titles ? "Full scan. Replaces the shared list with this card’s article titles."
             : row == 2           ? "Check the whole card. A large library can take longer."
                                  : "Choose which place to keep, or leave both as they are.",
             432, 4);
      c.hints(sync.relayBusy ? nullptr : row < 2 && (row ? places : titles) ? "Turn off" : "Select", "Back");
      return;
    }
    if (view == SignIn && sync.activation.phase == Activation::Off) show(Relay);
    if (view == SignIn) {
      sync.activation.paint(c, sync.hasRelay(), sync.relayPaused);
      return;
    }
    if (view == Relay) {
      pageTitle(c, "Folio Relay");
      if (sync.backups.checking) {
        c.text(24, 220, 25, "Checking your selection…", 432, 2, true);
        c.text(24, 330, 22, sync.backupTitle, 432, 4);
        c.text(24, 564, 20, "Only this copy can be backed up. Back cancels.", 432, 3);
        c.hints(nullptr, "Cancel", nullptr, nullptr);
        return;
      }
      if (!sync.hasRelay()) {
        c.text(24, 201, 25, "Receive books and articles on Wi-Fi", 432, 2, true);
        c.text(24, 289, 22,
               sync.linked
                   ? "Scan a code or sign in on your computer. You’ll confirm the link here."
                   : "Add a network in Menu > Wi-Fi. Or choose Sign in to set up Wi-Fi by Bluetooth.",
               432, 4);
        c.item(409, "Sign in to Folio", !row, 62);
        c.item(482, "Link with Bluetooth", row == 1, 62);
        c.text(24, 595, 20,
               row ? "Use this for self-hosting. Or power off and save /Folio/relay.json on the card."
                   : "No password to type on the Classic. Press Back to keep reading offline.",
               432, 3);
        if (sync.relayResult) c.text(24, 692, 19, sync.relayResult, 432, 2);
        c.hints("Select", "Back");
        return;
      }
      snprintf(label, sizeof(label), "%s    ·    %s", sync.relayState(),
               sync.relayStored ? "Reader link" : "Card link");
      c.text(24, 198, 26, label, 432, 1, true);
      if (*sync.relayChecked && (sync.linked || sync.relayOwnWifi)) {
        snprintf(label, sizeof(label), "Last Relay check   %s", sync.relayChecked);
        c.text(24, 237, 19, label);
      } else c.text(24, 237, 19,
                    sync.relayOwnWifi ? "Wi-Fi from the card"
                    : sync.linked     ? "Saved reader Wi-Fi"
                                      : SyncPanel::WifiHelp);
      c.text(24, 278, 20, sync.relayResult ? sync.relayResult : "Check for new books and deliveries.", 432, 2);
      const int rows = (sync.deliveryOnly ? 4 : 6) + int(sync.relayCanSkip);
      if (row >= rows) row = 0;
      if (sync.bookSync.remote.revision)
        snprintf(label, sizeof(label), "Book sync   ·   %s", sync.bookSync.label());
      else if (sync.backups.count)
        snprintf(label, sizeof(label), "Share books   ·   %u %s", sync.backups.count,
                 sync.backups.paused ? "paused" : "queued");
      else strcpy(label, "Share books…");
      const char* choices[] = {"Check now", sync.relayPaused ? "Resume Relay" : "Pause Relay",
                               "Disconnect…", sync.bookSync.remote.revision ? "Change library…" : "Sign in to Folio",
                               reading.conflict.kind ? "Reading sync   ·   Review"
                               : (reading.consent & ReadingState::Progress) ? "Reading sync   ·   Places on"
                                                                           : "Reading sync   ·   Places off",
                               label, "Try next"};
      for (int i = 0; i < rows; ++i) c.item(320 + 49 * i, choices[relayRow(i)], row == i, 45);
      const auto selectedRow = relayRow(row);
      if (sync.deliveryOnly) {
        c.text(24, 606, 21,
               selectedRow == Link ? "Keep your current link until you approve a replacement."
                                   : "Delivery only. Send books and articles from your web library. Book and "
                                     "reading sync use the main reader.", 432, 5);
        c.hints("Select", "Back");
        return;
      }
      const bool reviewBooks = sync.bookSync.needsReview() && !sync.relayBusy && !sync.relayPaused &&
                               !sync.relaySuspended && !sync.relayCanSkip;
      help = reviewBooks && selectedRow == Check ? "Press Next, then Select to review book sync."
             : reviewBooks && selectedRow == Copies ? "Press Select to choose which books to copy."
             : selectedRow == Copies && sync.bookSync.remote.revision ? "Choose what goes to Relay or download a book."
             : selectedRow == Copies ? "Share a list or back up one EPUB."
             : selectedRow == Skip ? "Keep the failed item queued and check for another."
             : selectedRow == Places ? "Share article titles or resume reading across devices."
             : selectedRow == Link ? "Keep your link until you approve a replacement."
             : selectedRow == Unlink ? "Review what stays on your reader."
             : selectedRow == Pause ? "Only Relay changes. Phone sync stays as it is."
             : sync.relayPaused    ? "Resume Relay to check for new items."
             : sync.relaySuspended ? "Saved books and articles still open offline."
             : sync.relayCanSkip   ? "Retry this item or choose Try next."
                                   : sync.bookSync.effective() == BookMode::All ? "Receive a delivery or sync books over Wi-Fi."
                                   : "One item per check. Change On wake in Menu > Updates.";
    } else if (view == Hub) {
      pageTitle(c, "Reading tools");
      for (int i = 0; i < 7; i++) {
        if (i == 1) snprintf(label, sizeof(label), "Downloads     ·    %d", d.count());
        if (i == 2) snprintf(label, sizeof(label), "Folio Relay    ·    %s", sync.relayState());
        c.item(164 + 69 * i, i == 1 || i == 2 ? label : menu[i], i == row, 62);
      }
      help = row == 0 && sync.relayEnabled() ? d.message
             : row == 0                      ? "Collect the queued items on your phone."
             : row == 1                      ? d.message
             : row == 2                      ? "Collect from your library on Wi-Fi, even without a phone."
             : row == 6                      ? "Compare your reading by week, month or year."
                                             : "Choose with Select. Back returns to Read.";
    } else if (view == Style) {
      bool epub = lib.current() && lib.current()->epub();
      pageTitle(c, epub ? "Book menu" : "Reading style");
      snprintf(label, sizeof(label), "%s size     ·    %u px", lib.current() ? "Book" : "Article",
               lib.current() ? lib.current()->position().size : unsigned(setting.px));
      c.item(175, label, row == 0);
      snprintf(label, sizeof(label), "Spacing     ·    %s",
               setting.spacing == 0   ? "Tight"
               : setting.spacing == 1 ? "Normal"
                                      : "Loose");
      c.item(255, label, row == 1);
      c.item(335, BookJob::faceName(setting.face), row == 2);
      if (epub) {
        c.item(415, "Remove from device…", row == 3);
        c.item(495, "Chapters", row == 4);
      }
      else if (home.inbox.proseOpen()) c.item(415, "Delete article…", row == 3);
      auto& f = custom ? custom->chain : lib.current() ? c.fonts : c.prose ? *c.prose : c.fonts;
      int px = lib.current() ? lib.current()->position().size : setting.px;
      const char* line = "A quiet moment to read.";
      c.run(f, 27, epub ? 616 : 557, px, line, line + strlen(line));
      help = epub && row == 3 ? "Remove this file from the Classic. Any Relay copy stays."
             : epub && row == 4 ? "Choose a chapter from the book’s contents."
                              : "Select cycles through choices. Back saves your place.";
    } else if (view == Privacy) {
      pageTitle(c, "History options");
      c.item(185, setting.paused ? "Resume tracking" : "Pause tracking", !row);
      if (canClear()) {
        snprintf(label, sizeof(label), "Clear all of %d…", period.focus.year);
        c.item(268, label, row == 1);
      } else c.text(24, 310, 21, "To clear a whole year, choose Year in Reading history.", 432, 3);
      help = "Only counts and reading positions are kept on the card.";
    } else if (view == Downloads) {
      pageTitle(c, "Downloads");
      row = std::min(row, d.count());
      c.item(164, "Retry pending downloads", !row, 66);
      for (int i = std::max(0, row - 1) / 4 * 4, y = 253; i < d.count() && y < 630; i++, y += 95) {
        c.text(38, y + 31, 22, d.title(i), 405, 1, true);
        if (row == i + 1) c.outline(24, y, 432, 88);
        if (!strcmp(d.status(i), "Downloading")) {
          snprintf(label, sizeof(label), "Downloading     %u%%",
                   unsigned(100ull * d.progress / std::max<uint32_t>(1, d.active.bytes)));
          c.text(38, y + 66, 18, label);
        } else c.text(38, y + 66, 18, d.status(i));
      }
      help = !sync.linked && !sync.relayEnabled() ? SyncPanel::WifiHelp : d.message;
    } else {
      pageTitle(c, view == Books ? "Remove books" : "Remove articles");
      snprintf(label, sizeof(label), "Review removal     ·    %d", marked);
      c.item(161, label, !row, 61);
      c.item(230, marked == total ? "Unmark all" : "Select all", row == 1, 61);
      for (int i = std::max(0, row - 2) / 5 * 5, y = 310; i < total && y < 640; i++, y += 66) {
        c.text(39, y + 37, 21, selected[i] ? "[x]" : "[ ]");
        c.text(85, y + 37, 21, view == Books ? lib.name(i) : home.inbox.listedItem(i).title, 354);
        if (row == i + 2) c.outline(24, y, 432, 62);
      }
      help = "Mark items, then choose Review removal.";
    }
    if (notice || help) c.text(24, 683, 19, notice ? notice : help, 430, 2);
    c.hints("Select", "Back");
  }
};
}  // namespace core
