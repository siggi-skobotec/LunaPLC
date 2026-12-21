// SPDX-License-Identifier: Apache-2.0
// Offline selection only. Emit seeds, never boards, images or scripted moves.
#include "block_fall.hpp"
#include <cstdio>

using namespace nsWordClock;

int main()
{
    std::puts("// SPDX-License-Identifier: Apache-2.0\n"
              "// Generated with tests/common/graphics/variants.sh. Each row is a target five-minute block.\n"
              "#pragma once\n#include <cstdint>\nnamespace nsWordClock::blocks {\n"
              "inline constexpr uint16_t variants[288][8] = {");
    for (unsigned minute=0;minute<1440;minute+=5) {
        cWordDisplay display;
        sView old,goal;
        display.select((minute+1435)%1440);
        display.capture(old.selection);
        display.select(minute);
        display.capture(goal.selection);
        unsigned valid=0;
        std::printf("    {");
        for (unsigned key=1;key<=UINT16_MAX && valid<8;++key) {
            cBlockFall game;
            game.reset(key*0x9e3779b9u);
            const sConfiguration config;
            for (unsigned t=0;t<game.config.maximum;t+=20) {
                game.advance({old,goal,t,t,game.config.maximum,true,false,config});
                if (game.phase()!=blocks::Phase::frozen) continue;
                bool ok=game.stats().successLines && game.stats().topOut>=16300;
                for (int i=0;i<225;++i)
                    if (goal.active(i) && !game.board().cells[i/15][i%15]) ok=false;
                if (ok) { std::printf("%s%u",valid ? ", " : "",key); ++valid; }
                break;
            }
        }
        if (valid!=8) {
            std::fprintf(stderr,"Only %u valid variants at minute %u\n",valid,minute);
            return 1;
        }
        std::printf("}, // %02u:%02u\n",minute/60,minute%60);
    }
    std::puts("};\n} // namespace nsWordClock::blocks");
}
