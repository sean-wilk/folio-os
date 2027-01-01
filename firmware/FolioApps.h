#pragma once
#include "FolioFiles.h"

namespace folio {
inline int named(Value list, const char* id) {
  int index = 0;
  for (Value f : list.as<Array>()) {
    if (same(str(f["id"]), id)) return index;
    ++index;
  }
  return -1;
}
inline bool namesValid(Value list, int max) {
  if (!list.is<Array>() || list.size() > static_cast<size_t>(max)) return false;
  int i = 0;
  for (Value f : list.as<Array>())
    if (!identifier(f["id"]) || named(list, str(f["id"])) != i++) return false;
  return true;
}
struct Values {
  int32_t fields[12]{};
  uint32_t screen = 0;
};
class Mini {
  Value app;
  Values state;
  Record<Values> store;

  bool validState(const Values& value) const {
    if (value.screen >= app["screens"].size()) return false;
    int i = 0;
    for (Value f : app["fields"].as<Array>()) {
      const auto v = value.fields[i++];
      if (v < f["min"].as<int>() || v > f["max"].as<int>()) return false;
    }
    return true;
  }
  static bool field(Value fields, Value id) { return identifier(id) && named(fields, str(id)) >= 0; }
  static bool format(Value fields, const Values* values, const char* text, char* output, size_t size) {
    size_t used = 0;
    while (*text) {
      if (*text == '}' || used + 1 >= size) return false;
      if (*text != '{') {
        output[used++] = *text++;
        continue;
      }
      const char* end = strchr(++text, '}');
      if (!end || end - text > 18) return false;
      char id[19]{};
      memcpy(id, text, end - text);
      int idx = named(fields, id);
      if (idx < 0) return false;
      int written = snprintf(output + used, size - used, "%d", values ? static_cast<int>(values->fields[idx]) : -99999);
      if (written < 0 || static_cast<size_t>(written) >= size - used) return false;
      used += written;
      text = end + 1;
    }
    output[used] = 0;
    return true;
  }
  static bool validBoard(Value board, Value actions) {
    Value map = board["map"], sprite = board["sprite"];
    if (board.size() != 2 || !map.is<Array>() || map.size()!=7 || !sprite.is<Array>() ||
        sprite.size()!=11 || actions.size()!=5) return false;
    const char* keys[] = {"Up","Down","Left","Right","Reset"};
    for (unsigned i=0;i<5;i++) if (!same(str(actions[i]["label"]),keys[i])) return false;
    int players=0;
    for(Value row:map.as<Array>()){
      if(!line(row,7) || strlen(str(row))!=7 || strspn(str(row),".#@*")!=7) return false;
      for(const char* p=str(row); *p; ++p) if(*p=='@') ++players;
    }
    bool ink=false;
    for(Value row:sprite.as<Array>()){
      if(!line(row,11)||strlen(str(row))!=11||strspn(str(row),".#")!=11) return false;
      if(strchr(str(row),'#')) ink=true;
    }
    return ink && players==1;
  }
  static bool validApp(Value a, char (&scratch)[320]) {
    Value f = a["fields"], screens = a["screens"];
    if (!same(str(a["format"]), "folio.app/1") || !line(a["name"], 20) || !line(a["description"], 100) ||
        !namesValid(f, 12) || !namesValid(screens, 12) || !screens.size())
      return false;
    for (Value def : f.as<Array>()) {
      if (!number(def["min"]) || !number(def["max"]) || def["min"].as<int>() >= def["max"].as<int>() ||
          !number(def["start"], def["min"].as<int>(), def["max"].as<int>()))
        return false;
    }

    for (Value panel : screens.as<Array>()) {
      Value actions = panel["actions"];
      if (!panel["board"].isNull() &&
          (strncmp(str(a["id"]), "game_", 5) || !panel["meter"].isNull() ||
           !validBoard(panel["board"], actions))) return false;
      if (!line(panel["heading"], 32) || !line(panel["caption"], 86) ||
          !format(f, nullptr, str(panel["heading"]), scratch, sizeof(scratch)) ||
          !format(f, nullptr, str(panel["caption"]), scratch, sizeof(scratch)) ||
          (!panel["meter"].isNull() && !field(f, panel["meter"])) || !actions.is<Array>() || !actions.size() ||
          actions.size() > 5)
        return false;
      for (Value button : actions.as<Array>()) {
        Value changes = button["changes"], branch = button["branch"];
        if (!line(button["label"], 28) || !format(f, nullptr, str(button["label"]), scratch, sizeof(scratch)) ||
            (!button["check"].isNull() && !field(f, button["check"])) ||
            (!button["to"].isNull() && !field(screens, button["to"])) ||
            (changes.isNull() && branch.isNull() && button["to"].isNull()))
          return false;
        if (!branch.isNull()) {
          const char* test = str(branch["test"]);
          if (!field(f, branch["field"]) || !field(screens, branch["to"]) || !number(branch["value"]) ||
              !(same(test, "eq") || same(test, "gte") || same(test, "lte")))
            return false;
        }
        if (!changes.isNull() && (!changes.is<Array>() || !changes.size() || changes.size() > 8)) return false;
        for (Value c : changes.as<Array>()) {
          if (!field(f, c["field"])) return false;
          Value def = f[named(f, str(c["field"]))];
          if (same(str(c["op"]), "toggle")) {
            if (!c["value"].isNull() || def["min"].as<int>() != 0 || def["max"].as<int>() != 1) return false;
          } else if (!(same(str(c["op"]), "add") || same(str(c["op"]), "set")) || !number(c["value"]))
            return false;
        }
      }
    }
    return true;
  }

 public:
  static bool valid(Value root, char (&scratch)[320]) {
    Value apps = root["apps"];
    if (!same(str(root["format"]), "folio.shelf/1") || !namesValid(apps, 12) || !apps.size()) return false;
    for (Value a : apps.as<Array>())
      if (!validApp(a, scratch)) return false;
    return true;
  }
  bool start(Value a) {
    app = a;
    Fingerprint tag;
    serializeJson(app, tag);
    char id[32];
    snprintf(id, sizeof(id), "app_%s", str(a["id"]));
    if (store.load(id, tag.code, state) && validState(state)) return true;
    state = {};
    int i = 0;
    for (Value f : app["fields"].as<Array>()) state.fields[i++] = f["start"].as<int>();
    return !store.failed();
  }
  Value panel() const { return app["screens"][state.screen]; }
  const char* expand(Value v, char* out, size_t cap) const {
    return format(app["fields"], &state, str(v), out, cap) ? out : "...";
  }
  int checked(Value a) const {
    const auto index = named(app["fields"], str(a["check"]));
    return index < 0 ? -1 : state.fields[index] != 0;
  }
  int percent() const {
    const int idx = named(app["fields"], str(panel()["meter"]));
    if (idx < 0) return -1;
    Value f = app["fields"][idx];
    const int lo = f["min"].as<int>(), span = f["max"].as<int>() - lo;
    return ((state.fields[idx] - lo) * 100 + span / 2) / span;
  }
  bool step(size_t selected) {
    Value button = panel()["actions"][selected];
    if (button.isNull()) return false;
    Values next = state;
    for (Value c : button["changes"].as<Array>()) {
      const int idx = named(app["fields"], str(c["field"]));
      if (idx < 0 || idx >= 12) return false;
      Value f = app["fields"][idx];
      const int prev = next.fields[idx], arg = c["value"].as<int>();
      int n = same(str(c["op"]), "toggle") ? 1 - prev : same(str(c["op"]), "add") ? prev + arg : arg;
      next.fields[idx] = std::clamp(n, f["min"].as<int>(), f["max"].as<int>());
    }
    Value b = button["branch"], dest = button["to"];
    if (!b.isNull()) {
      int idx = named(app["fields"], str(b["field"]));
      if (idx < 0 || idx >= 12) return false;
      int val = next.fields[idx], goal = b["value"].as<int>();
      const char* test = str(b["test"]);
      if (same(test, "eq") ? val == goal : same(test, "gte") ? val >= goal : val <= goal) dest = b["to"];
    }
    if (!dest.isNull()) next.screen = named(app["screens"], str(dest));
    if (!validState(next) || !store.save(next)) return false;
    state = next;
    return true;
  }
};
}  // namespace folio
