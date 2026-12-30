// Host adapter for the GPLv3 FM1 Open simulator (one DLL mapping per instance).
#include "instrument.h"
#include <string.h>
void groove_midi_panel_reset(void) {}
void groove_midi_panel_track_reset(unsigned track) { (void)track; }
extern void sim_boot(unsigned);
extern unsigned char *sim_file(void);
extern int sim_import(unsigned);
extern int sim_export(void);
unsigned sc_flash_size(void) { return GROOVE_FLASH_BYTES; }
int sc_example(void) {
    sim_boot(1);
    struct groove_project p;
    if (groove_factory_build(3, &p))
        return -1;
    memset(p.step, 0, sizeof p.step);
    memcpy(p.name, "BLUE ORBIT  ", 12);
    p.tempo = 96;
    p.sequence.swing = 0;
    for (unsigned bar = 0; bar < 4; bar++) {
        const unsigned char keys[] = {62, 69, 65, 76, 72, 69, 60, 67};
        const unsigned char time[] = {0, 3, 5, 7, 10, 11, 13, 15};
        const int offset[] = {0, -2, 3, -5};
        for (int i = 0; i < 8; i++) {
            struct groove_step *s = &p.step[0][16 * bar + time[i]];
            s->note = keys[(i + bar) % 8] + offset[bar];
            s->velocity = i % 3 == 0 ? 98 : 67;
            s->drums = 9 << 5;
        }
    }
    memcpy(sim_file(), &p, sizeof p);
    if (sim_import(sizeof p) || sim_export())
        return -1;
    return GROOVE_PROJECT_TUNED_BYTES;
}
