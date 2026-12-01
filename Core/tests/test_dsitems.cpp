// The DS games' items of each map (Engine/dsdata/items_gen.h, tools/gen_ds_items.py): every map's range in its table,
// every item, kind and flag possible for its game, a gift with no flag only one kept for good (the bag says), and a few
// maps' items as the decompilations have them.
#include <cstdio>
#include <iterator>
#include "items_gen.h"

using namespace ds_items_data;

static int failures;
#define CHECK(c)                                                       \
  do {                                                                 \
    if (!(c)) {                                                        \
      std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);     \
      ++failures;                                                      \
    }                                                                  \
  } while (0)

template <size_t NI, size_t NM>
static void table(const char* name, const Item (&items)[NI], const Range (&maps)[NM], int flags, int kept1, int kept2,
                  int kept3, int kept4) {
  size_t count = 0;
  for (const Range& r : maps) {
    CHECK(r.start + r.count <= NI);
    count += r.count;
  }
  CHECK(count > 300);
  for (const Range& r : maps)
    for (int i = r.start; i < r.start + r.count; ++i) {
      const Item& it = items[i];
      CHECK(it.item > 0 && it.item < 640);
      CHECK(it.kind <= 2);
      CHECK(it.flag < flags);
      const bool kept = (it.item >= kept1 && it.item < kept2) || (it.item >= kept3 && it.item < kept4);
      if (!it.flag) {
        CHECK(it.kind == 2 && kept);
      }
    }
  std::printf("%s: %zu items on %zu maps\n", name, count, NM);
}

template <size_t NI, size_t NM>
static bool has(const Item (&items)[NI], const Range (&maps)[NM], int map, int item, int flag, int kind) {
  const Range r = maps[map];
  for (int i = r.start; i < r.start + r.count; ++i)
    if (items[i].item == item && items[i].flag == flag && items[i].kind == kind)
      return true;
  return false;
}

int main() {
  table("Platinum", ptItems, ptMaps, 2912, 328, 468, 0, 0);
  table("HeartGold / SoulSilver", johtoItems, johtoMaps, 2912, 328, 485, 501, 537);
  table("Black / White", bwItems, bwMaps, 2912, 328, 468, 616, 639);
  table("Black 2 / White 2", b2Items, b2Maps, 3064, 328, 468, 616, 639);
  // Platinum's Route 202 (header 343): its Potion (FLAG_OBTAINED_ROUTE_202_POTION) and its hidden Stardust
  CHECK(has(ptItems, ptMaps, 343, 17, 1014, 0));
  CHECK(has(ptItems, ptMaps, 343, 90, 891, 1));
  // Jubilife City (3): the Vs. Recorder and the coupons, given (in the bag once given)
  CHECK(has(ptItems, ptMaps, 3, 465, 0, 2));
  CHECK(has(ptItems, ptMaps, 3, 460, 0, 2));
  // Mr. creature's house (HeartGold / SoulSilver's 143): the Mystery Egg (in the bag once given)
  CHECK(has(johtoItems, johtoMaps, 143, 484, 0, 2));
  // ...and the Exp. Share, its flag set after the gift's message
  CHECK(has(johtoItems, johtoMaps, 143, 216, 108, 2));
  // Platinum's Lunar Wing lies about with the item-ball script but is an event's: not an item to pick up
  for (const Item& it : ptItems)
    CHECK(!(it.item == 453 && it.kind == 0));
  if (failures)
    std::fprintf(stderr, "%d failed\n", failures);
  return failures ? 1 : 0;
}
