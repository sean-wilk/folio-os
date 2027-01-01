#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace folio {
enum class Page : uint8_t { Apps, Reading };
enum class Action : uint8_t {
  Brief,
  Calendar,
  Weather,
  Mail,
  Agents,
  Settings,
  Shelf,
  Read,
  Library,
  Files,
  Usb,
  Transfer,
  Custom,
  Marks,
  Resume,
  Book
};
constexpr uint8_t MAX_RECENT = 3;
constexpr int CELLS = 6;
constexpr const char* KEYS[] = {"brief",   "calendar", "weather", "mail",     "agents", "settings", "shelf", "read",
                                "library", "files",    "usb",     "transfer", "page",   "marks",    "resume"};
constexpr int KEYS_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);
constexpr int CORE = 12;
constexpr int PAGES = 3;

struct Layout {
  char title[88] = "";
  char pageTitle[36] = "";
  Action order[CELLS] = {Action::Brief, Action::Calendar, Action::Weather,
                         Action::Mail,  Action::Agents,   Action::Settings};
  uint8_t count = CELLS, first = 0, theme = 0, cadence = 0, visible = 63;
  bool valid() const {
    if (count < 2 || count > CELLS || theme > 3 || cadence > 2 || first > 1 || title[sizeof(title) - 1] ||
        pageTitle[sizeof(pageTitle) - 1])
      return false;
    uint32_t mask = 0;
    for (int i = 0; i < count; ++i) {
      const auto id = static_cast<int>(order[i]);
      if (id >= KEYS_COUNT || mask & (1u << id)) return false;
      mask |= 1u << id;
    }
    return (mask & (1u << static_cast<int>(Action::Settings))) &&
           static_cast<bool>(mask & (1u << static_cast<int>(Action::Custom))) == static_cast<bool>(pageTitle[0]);
  }
};

struct Menu {
  Page page = Page::Apps;
  uint8_t tool = 0, row = 0, books = 0, toolCount = 0;
  Action tools[PAGES * CELLS]{};
  Layout layout;
  void arrange() {
    toolCount = 0;
    for (int i = 0; i < layout.count; ++i) tools[toolCount++] = layout.order[i];
    for (int i = 6; i < CORE + 6; ++i) {
      const auto a = static_cast<Action>(i % CORE);
      if (std::find(tools, tools + toolCount, a) == tools + toolCount) tools[toolCount++] = a;
    }
    tool = 0;
  }
  int grid() const { return tool < layout.count ? 0 : 1 + (tool - layout.count) / CELLS; }
  int grids() const { return 1 + (toolCount - layout.count + CELLS - 1) / CELLS; }
  int gridStart() const { return grid() == 0 ? 0 : layout.count + (grid() - 1) * CELLS; }
  void select(Action a) {
    for (int i = 0; i < toolCount; ++i)
      if (tools[i] == a) tool = i;
  }
  int count() const { return page == Page::Apps ? toolCount : books + 2; }
  void move(int direction) {
    auto& index = page == Page::Apps ? tool : row;
    index = (index + count() + direction) % count();
  }
  void flip() { page = page == Page::Apps ? Page::Reading : Page::Apps; }
  Action action() const {
    if (page == Page::Apps) return tools[tool];
    if (row < books) return Action::Book;
    return row == books ? Action::Library : Action::Files;
  }
};
constexpr int calendarDay(int year, int dayOfYear) {
  const int prior = year - 1;
  return 365 * prior + prior / 4 - prior / 100 + prior / 400 + dayOfYear;
}
constexpr int sceneIndex(int day, int hour, int theme = 0, int cadence = 0) {
  const int slot = cadence == 2 ? 0 : cadence == 1 ? day : day * 2 + (hour < 6 ? -1 : hour < 18 ? 0 : 1);
  const int base = (slot % 6 + 6) % 6;
  if (!theme) return base;
  const int pick = theme - 1;
  return pick + ((pick % 2 != base % 2) ? 3 : 0);
}
}  // namespace folio
