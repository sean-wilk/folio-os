#pragma once
#include "FolioFiles.h"
namespace core {
struct Pins {
  struct Item {
    char id[32]{}, name[112]{};
  };
  struct List {
    uint8_t count = 0;
    Item items[5]{};
  } list;
  folio::Record<List> file;
  void begin() {
    if (!file.load("pins", 1, list) || list.count > 5) list = {};
    for (int i = 0; i < list.count; i++)
      if (list.items[i].id[31] || list.items[i].name[111]) list = {};
  }
  int index(const char* id) const {
    for (int i = 0; i < list.count; i++)
      if (!strcmp(list.items[i].id, id)) return i;
    return -1;
  }
  const char* toggle(const char* id, const char* name) {
    List next = list;
    int at = index(id);
    if (at >= 0) {
      for (int i = at; i + 1 < next.count; i++) next.items[i] = next.items[i + 1];
      next.items[--next.count] = {};
    } else {
      if (next.count >= 5) return "Five pins full. Unpin an app first.";
      Item& slot = next.items[next.count++];
      if (strlen(id) >= sizeof(slot.id) || strlen(name) >= sizeof(slot.name))
        return "This name is too long to pin.";
      strcpy(slot.id, id);
      strcpy(slot.name, name);
    }
    if (!file.save(next)) return "Cannot save pins. Check the card.";
    list = next;
    return nullptr;
  }
};
}  // namespace core
