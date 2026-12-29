// Writes the shop's prices for the online server's checks (server/modules/prices.lua).
// After changing a price or adding an item in cpp/shop.hpp, run:
//   g++ -std=c++17 -Icpp tools/export_prices.cpp -o /tmp/export_prices && /tmp/export_prices > server/modules/prices.lua
#include <cstdio>

#include "shop.hpp"

int main() {
    std::printf("-- Made by tools/export_prices.cpp from cpp/shop.hpp: don't edit by hand.\n");
    std::printf("-- coins: price in MarsCoin (0: not sold for MarsCoin); gems: a MarsGem a day.\n");
    std::printf("return {\n");
    for (const ShopItem& it : kShop)
        std::printf("  [\"%s\"] = {coins = %d, gems = %d},\n", it.id, it.limited != LIMIT_NONE ? 0 : it.price, it.limited != LIMIT_NONE ? 1 : 0);
    std::printf("}\n");
}
