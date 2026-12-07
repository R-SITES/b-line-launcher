// vram-state.c - print Level Zero Sysman device memory for EVERY device as a JSON array,
// the same numbers the engine's l0::vram_state() reads (zesMemoryGetProperties + zesMemoryGetState).
//
// usage: vram-state [domain:bus:device.function]
//   no argument: every device with on-board memory (multi-GPU ready)
//   argument:    only that PCI device (e.g. 0000:03:00.0)
//
// prints [{"pci":"0000:03:00.0","name":"Intel(R) Arc(TM) Pro B70 Graphics",
//          "total_gib":31.891,"free_gib":0.253,"used_gib":31.638}, ...]
// or {"error":"..."} and exits non-zero.

#include <level_zero/zes_api.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CARDS 32

// print a C string as a JSON string body (escape quote, backslash, control chars)
static void json_str(const char *s) {
    putchar('"');
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\') printf("\\%c", *p);
        else if (*p < 0x20) printf("\\u%04x", *p);
        else putchar(*p);
    }
    putchar('"');
}

int main(int argc, char **argv) {
    unsigned fd = 0, fb = 0, fdv = 0, ff = 0;
    int have_filter = 0;
    if (argc > 1) {
        unsigned d, b, dv, f;
        if (sscanf(argv[1], "%x:%x:%x.%x", &d, &b, &dv, &f) == 4) {
            fd = d; fb = b; fdv = dv; ff = f;
            have_filter = 1;
        }
    }
    if (zesInit(0) != ZE_RESULT_SUCCESS) { printf("{\"error\":\"zesInit failed\"}\n"); return 1; }
    uint32_t nd = 0;
    if (zesDriverGet(&nd, NULL) != ZE_RESULT_SUCCESS || nd == 0) { printf("{\"error\":\"no driver\"}\n"); return 1; }
    zes_driver_handle_t *drivers = (zes_driver_handle_t *)calloc(nd, sizeof(*drivers));
    if (!drivers) { printf("{\"error\":\"oom\"}\n"); return 1; }
    zesDriverGet(&nd, drivers);

    char pci[MAX_CARDS][32];
    char name[MAX_CARDS][128];
    double total[MAX_CARDS], freeb[MAX_CARDS];
    int ncards = 0;

    for (uint32_t i = 0; i < nd && ncards < MAX_CARDS; i++) {
        uint32_t n = 0;
        zesDeviceGet(drivers[i], &n, NULL);
        zes_device_handle_t *devs = n ? (zes_device_handle_t *)calloc(n, sizeof(*devs)) : NULL;
        if (n && !devs) continue;
        zesDeviceGet(drivers[i], &n, devs);
        for (uint32_t j = 0; j < n && ncards < MAX_CARDS; j++) {
            zes_pci_properties_t pp;
            memset(&pp, 0, sizeof pp);
            pp.stype = ZES_STRUCTURE_TYPE_PCI_PROPERTIES;
            if (zesDevicePciGetProperties(devs[j], &pp) != ZE_RESULT_SUCCESS) continue;
            if (have_filter && (pp.address.domain != fd || pp.address.bus != fb ||
                                pp.address.device != fdv || pp.address.function != ff)) continue;
            // sum this card's on-board (ZES_MEM_LOC_DEVICE) memory
            double ct = 0, cf = 0;
            uint32_t nm = 0;
            zesDeviceEnumMemoryModules(devs[j], &nm, NULL);
            zes_mem_handle_t *mems = nm ? (zes_mem_handle_t *)calloc(nm, sizeof(*mems)) : NULL;
            if (nm && !mems) continue;
            zesDeviceEnumMemoryModules(devs[j], &nm, mems);
            for (uint32_t k = 0; k < nm; k++) {
                zes_mem_properties_t mp;
                memset(&mp, 0, sizeof mp);
                mp.stype = ZES_STRUCTURE_TYPE_MEM_PROPERTIES;
                if (zesMemoryGetProperties(mems[k], &mp) != ZE_RESULT_SUCCESS) continue;
                if (mp.location != ZES_MEM_LOC_DEVICE) continue;
                zes_mem_state_t st;
                memset(&st, 0, sizeof st);
                st.stype = ZES_STRUCTURE_TYPE_MEM_STATE;
                if (zesMemoryGetState(mems[k], &st) != ZE_RESULT_SUCCESS) continue;
                ct += st.size ? (double)st.size : (double)mp.physicalSize;
                cf += (double)st.free;
            }
            free(mems);
            if (ct <= 0) continue;  // no on-board memory (e.g. a CPU root device) - skip
            snprintf(pci[ncards], sizeof pci[ncards], "%04x:%02x:%02x.%x",
                     pp.address.domain, pp.address.bus, pp.address.device, pp.address.function);
            zes_device_properties_t dp;
            memset(&dp, 0, sizeof dp);
            dp.stype = ZES_STRUCTURE_TYPE_DEVICE_PROPERTIES;
            const char *nm2 = "";
            if (zesDeviceGetProperties(devs[j], &dp) == ZE_RESULT_SUCCESS) {
                if (dp.modelName[0]) nm2 = dp.modelName;
                else if (dp.brandName[0]) nm2 = dp.brandName;
            }
            snprintf(name[ncards], sizeof name[ncards], "%s", nm2);
            total[ncards] = ct; freeb[ncards] = cf;
            ncards++;
        }
        free(devs);
    }
    if (ncards == 0) { printf("{\"error\":\"no device memory\"}\n"); return 1; }

    printf("[");
    for (int c = 0; c < ncards; c++) {
        if (c) printf(",");
        printf("{\"pci\":");
        json_str(pci[c]);
        printf(",\"name\":");
        json_str(name[c]);
        printf(",\"total_gib\":%.3f,\"free_gib\":%.3f,\"used_gib\":%.3f}",
               total[c] / 1073741824.0, freeb[c] / 1073741824.0,
               (total[c] - freeb[c]) / 1073741824.0);
    }
    printf("]\n");
    free(drivers);
    return 0;
}
