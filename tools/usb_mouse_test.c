/* Host-side USB HID mouse report test: the report-ID prefix must
 * come from the report descriptor / boot-protocol switch, never
 * from guessing at the report bytes. Guessing misread a 5-byte
 * boot report "left held, dx = 3" (01 03 ...) as report ID 1,
 * losing the click and swapping the axes, and parsed other
 * report IDs multiplexed on the same endpoint as mouse input.
 * Build: gcc -O1 -fsanitize=address -o /tmp/usb_mouse_test \
 *            tools/usb_mouse_test.c
 * Run: /tmp/usb_mouse_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../uefi/main.c"

static int fails;
static void check(const char *label, int cond)
{
    if (!cond) {
        printf("FAIL %s\n", label);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}

/* Standard boot-mouse report descriptor (no report ID). */
static const u8 desc_boot_mouse[] = {
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,
    0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05,
    0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xc0, 0xc0
};
/* Composite receiver: keyboard collection with ID 1 first, then a
 * mouse collection with ID 2 declared inside it. */
static const u8 desc_receiver[] = {
    0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xc0,
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x02, 0x09, 0x01,
    0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00,
    0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
    0x75, 0x03, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xc0, 0xc0
};
/* Report ID declared before the mouse collection. */
static const u8 desc_id_before[] = {
    0x05, 0x01, 0x09, 0x02, 0x85, 0x03, 0xa1, 0x01,
    0x09, 0x30, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x01,
    0x81, 0x06, 0xc0
};
/* Keyboard only: no mouse collection. */
static const u8 desc_keyboard[] = {
    0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7, 0x75, 0x01, 0x95, 0x08,
    0x81, 0x02, 0xc0
};
/* Two-byte usage page / usage items. */
static const u8 desc_wide_usage[] = {
    0x06, 0x01, 0x00, 0x0a, 0x02, 0x00, 0xa1, 0x01,
    0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xc0
};
/* Extended (4-byte) usage: page 1 in the high half. */
static const u8 desc_extended_usage[] = {
    0x0b, 0x02, 0x00, 0x01, 0x00, 0xa1, 0x01, 0x85, 0x04,
    0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xc0
};
/* Long item before the mouse collection, truncated item at the
 * end: neither may derail or overrun the walk. */
static const u8 desc_long_and_truncated[] = {
    0xfe, 0x03, 0x99, 0xaa, 0xbb, 0xcc,
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x05,
    0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xc0,
    0x06, 0x01
};

static int parse(const u8 *r, int got, int report_id,
                 int *left, int *right, int *dx, int *dy, int *wheel)
{
    *left = *right = *dx = *dy = *wheel = 99;
    return usb_mouse_parse_report(r, got, report_id,
                                  left, right, dx, dy, wheel);
}

int main(void)
{
    int left, right, dx, dy, wheel;

    check("boot mouse descriptor has no report id",
          hid_mouse_report_id(desc_boot_mouse,
                              (int)sizeof(desc_boot_mouse)) == 0);
    check("receiver descriptor mouse id is 2, not keyboard id 1",
          hid_mouse_report_id(desc_receiver,
                              (int)sizeof(desc_receiver)) == 2);
    check("report id before collection is found",
          hid_mouse_report_id(desc_id_before,
                              (int)sizeof(desc_id_before)) == 3);
    check("keyboard-only descriptor has no mouse",
          hid_mouse_report_id(desc_keyboard,
                              (int)sizeof(desc_keyboard)) == -1);
    check("two-byte usage items are understood",
          hid_mouse_report_id(desc_wide_usage,
                              (int)sizeof(desc_wide_usage)) == 0);
    check("extended usage is understood",
          hid_mouse_report_id(desc_extended_usage,
                              (int)sizeof(desc_extended_usage)) == 4);
    check("long item skipped, truncated tail ignored",
          hid_mouse_report_id(desc_long_and_truncated,
                              (int)sizeof(desc_long_and_truncated)) == 5);
    check("empty descriptor has no mouse",
          hid_mouse_report_id(desc_boot_mouse, 0) == -1);

    /* Regression: 5-byte boot report, left held, dx = 3. The old
     * guess treated 01 as a report ID and dropped the click. */
    static const u8 boot_click[] = { 1, 3, 0xfe, 1, 0 };
    check("boot report left click with small dx keeps the click",
          parse(boot_click, 5, 0, &left, &right, &dx, &dy, &wheel) &&
          left == 1 && right == 0 && dx == 3 && dy == -2 && wheel == 1);
    static const u8 boot_right[] = { 2, 0, 5, 0, 0 };
    check("boot report right click with dx = 0 keeps the click",
          parse(boot_right, 5, 0, &left, &right, &dx, &dy, &wheel) &&
          left == 0 && right == 1 && dx == 0 && dy == 5 && wheel == 0);
    static const u8 boot_short[] = { 1, 0xff, 2 };
    check("3-byte boot report has no wheel byte",
          parse(boot_short, 3, 0, &left, &right, &dx, &dy, &wheel) &&
          left == 1 && dx == -1 && dy == 2 && wheel == 0);

    static const u8 id_click[] = { 2, 1, 3, 0xfe, 1 };
    check("id-prefixed report decodes after its id",
          parse(id_click, 5, 2, &left, &right, &dx, &dy, &wheel) &&
          left == 1 && right == 0 && dx == 3 && dy == -2 && wheel == 1);
    static const u8 other_id[] = { 3, 1, 10, 10, 0 };
    check("other report id on the endpoint is not mouse input",
          !parse(other_id, 5, 2, &left, &right, &dx, &dy, &wheel));
    static const u8 id_short[] = { 2, 1, 2 };
    check("id-prefixed report too short is dropped",
          !parse(id_short, 3, 2, &left, &right, &dx, &dy, &wheel));
    static const u8 tiny[] = { 1, 2 };
    check("report too short is dropped",
          !parse(tiny, 2, 0, &left, &right, &dx, &dy, &wheel));

    /* Unknown format keeps the old guess as a last resort. */
    check("unknown format still guesses an id prefix",
          parse(id_click, 5, -1, &left, &right, &dx, &dy, &wheel) &&
          left == 1 && dx == 3 && dy == -2 && wheel == 1);

    if (fails)
        printf("%d FAILURES\n", fails);
    return fails != 0;
}
