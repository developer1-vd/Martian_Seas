// Writes the shop's prices for the online server's checks (server/supabase/prices.sql).
// After changing a price or adding an item in cpp/shop.hpp, run:
//   g++ -std=c++17 -Icpp tools/export_prices.cpp -o /tmp/export_prices && /tmp/export_prices --sql > server/supabase/prices.sql
// then run prices.sql in the Supabase project's SQL editor. (Without --sql it
// prints the same list as a Lua table.)
#include <cstdio>
#include <cstring>

#include "shop.hpp"

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--sql") == 0) {
        std::printf("-- Made by tools/export_prices.cpp --sql from cpp/shop.hpp: don't edit by hand.\n");
        std::printf("-- Run it in the Supabase SQL editor after schema.sql, and again whenever prices change.\n");
        std::printf("-- coins: price in MarsCoin (0: not sold for MarsCoin); gems: a MarsGem a day.\n");
        std::printf("delete from ms_private.prices;\ninsert into ms_private.prices (id, coins, gems) values\n");
        size_t n = sizeof kShop / sizeof kShop[0];
        for (size_t i = 0; i < n; ++i) {
            const ShopItem& it = kShop[i];
            std::printf("  ('%s', %d, %d)%s\n", it.id, it.limited != LIMIT_NONE ? 0 : it.price, it.limited != LIMIT_NONE ? 1 : 0,
                        i + 1 < n ? "," : ";");
        }
        return 0;
    }
    std::printf("-- Made by tools/export_prices.cpp from cpp/shop.hpp: don't edit by hand.\n");
    std::printf("-- coins: price in MarsCoin (0: not sold for MarsCoin); gems: a MarsGem a day.\n");
    std::printf("return {\n");
    for (const ShopItem& it : kShop)
        std::printf("  [\"%s\"] = {coins = %d, gems = %d},\n", it.id, it.limited != LIMIT_NONE ? 0 : it.price, it.limited != LIMIT_NONE ? 1 : 0);
    std::printf("}\n");
}
