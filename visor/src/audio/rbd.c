/* rbd.c - Return by Death easter egg */
#include "rbd.h"
#include <efilib.h>
#include "efi_helpers.h"
#include "capture.h"

#define RBD_ODDS        50

#define RBD_MARKER      L"\\EFI\\visor\\rbd.arm"
#define RBD_MARKER_TAG  "VISOR-RBD-1\n"

static int rbd_marker_present(void) {
    EFI_FILE_PROTOCOL *root = efi_boot_volume_root();
    if (!root) return 0;
    int found = efi_file_exists_root(root, RBD_MARKER);
    root->Close(root);
    return found;
}

static void rbd_marker_clear(void) {
    EFI_FILE_PROTOCOL *root = efi_boot_volume_root();
    if (!root) return;
    EFI_FILE_PROTOCOL *f = NULL;
    EFI_STATUS st = root->Open(root, &f, RBD_MARKER,
                               EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (!EFI_ERROR(st) && f) f->Delete(f);
    root->Close(root);
}

static void rbd_marker_write(void) {
    static const CHAR8 tag[] = RBD_MARKER_TAG;
    EFI_STATUS st = cap_save_file(RBD_MARKER, (const UINT8*)tag,
                                  sizeof(tag) - 1);
    if (EFI_ERROR(st))
        efi_log(L"rbd: could not write the marker - the loop holds this time");
}

void rbd_arm_on_reboot(int enabled) {
    if (!enabled) return;
    if (efi_rand() % RBD_ODDS != 0) return;
    efi_log(L"rbd: the die came up wrong - arming Return by Death");
    rbd_marker_write();
}

int rbd_check_and_play(gui_state_t *gui) {
    if (!rbd_marker_present()) return 0;

    efi_log(L"rbd: marker found - Return by Death");
    rbd_marker_clear();

    gui_rbd_screen(gui);
    return 1;
}
