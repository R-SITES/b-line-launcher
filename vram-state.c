// vram-state.c - print Level Zero Sysman device memory as JSON, the same numbers
// the engine's l0::vram_state() reads (zesMemoryGetProperties + zesMemoryGetState).
//
// usage: vram-state [domain:bus:device.function]
//   no argument: the first device with on-board memory
//   argument:    only that PCI device (e.g. 0000:03:00.0)
//
// prints {"pci":"0000:03:00.0","total_gib":31.25,"free_gib":0.94,"used_gib":30.31}
// or {"error":"..."} and exits non-zero.

#include <level_zero/zes_api.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

    double total = 0, freeb = 0;
    int found = 0;
    char pci[32] = "";
    for (uint32_t i = 0; i < nd && !found; i++) {
        uint32_t n = 0;
        zesDeviceGet(drivers[i], &n, NULL);
        zes_device_handle_t *devs = n ? (zes_device_handle_t *)calloc(n, sizeof(*devs)) : NULL;
        if (n && !devs) continue;
        zesDeviceGet(drivers[i], &n, devs);
        for (uint32_t j = 0; j < n && !found; j++) {
            zes_pci_properties_t pp;
            memset(&pp, 0, sizeof pp);
            pp.stype = ZES_STRUCTURE_TYPE_PCI_PROPERTIES;
            if (zesDevicePciGetProperties(devs[j], &pp) != ZE_RESULT_SUCCESS) continue;
            if (have_filter && (pp.address.domain != fd || pp.address.bus != fb ||
                                pp.address.device != fdv || pp.address.function != ff)) continue;
            snprintf(pci, sizeof pci, "%04x:%02x:%02x.%x",
                     pp.address.domain, pp.address.bus, pp.address.device, pp.address.function);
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
                total += st.size ? (double)st.size : (double)mp.physicalSize;
                freeb += (double)st.free;
                found = 1;
            }
            free(mems);
        }
        free(devs);
    }
    if (!found || total <= 0) { printf("{\"error\":\"no device memory\"}\n"); return 1; }
    printf("{\"pci\":\"%s\",\"total_gib\":%.3f,\"free_gib\":%.3f,\"used_gib\":%.3f}\n",
           pci, total / 1073741824.0, freeb / 1073741824.0, (total - freeb) / 1073741824.0);
    return 0;
}
