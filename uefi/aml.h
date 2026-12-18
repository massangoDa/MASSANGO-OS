/* --- ACPI AML subset interpreter -----------------------------------------
 * Enough AML to evaluate battery _BST/_BIF/_BFC, AC adapter _PSR and
 * backlight _BCL/_BCM/_BQC on real laptop firmware: namespace indexing
 * (Scope/Device/Name/Method/OperationRegion/Field/IndexField), method
 * execution with locals/args, arithmetic/logic, If/Else/While, packages,
 * buffers, strings, EC (EmbeddedControl) + SystemMemory + SystemIO +
 * CMOS field access. Not a full ACPICA: no GPEs, no PCI config regions,
 * no SMBus/GPIO serial regions (those read as 0 and are reported).
 * Every evaluation is step-capped so broken firmware AML cannot hang
 * the shell. */
static u8 inb(u16 port);
static void outb(u16 port, u8 value);

#define AML_MAX_OBJECTS 8192
#define AML_PATH_LEN 96
enum {
    AML_OBJ_NAME = 1, AML_OBJ_METHOD, AML_OBJ_REGION, AML_OBJ_FIELD,
    AML_OBJ_INDEXFIELD, AML_OBJ_BANKFIELD
};
typedef struct {
    char path[AML_PATH_LEN];
    char aux[AML_PATH_LEN];     /* field: region / index path */
    char aux2[AML_PATH_LEN];    /* indexfield: data path; bank: bank fld */
    u8 type;
    u8 space;                   /* region address space */
    u8 access;                  /* field access type */
    u8 arg_count;               /* method */
    u64 ival;                   /* name int / bank value */
    u64 offset, length;         /* region (evaluated, cached) */
    const u8 *data;             /* method body / name data / offset term */
    const u8 *data2;            /* region length term */
    int data_len;
    int bit_off, bit_len;       /* field */
    int region_ready;
} aml_obj;
static aml_obj g_aml_objs[AML_MAX_OBJECTS];
static int g_aml_obj_count;
static int g_aml_ready;
static int g_aml_error;         /* last failing opcode, for diagnostics */
static char g_aml_error_path[AML_PATH_LEN];

#define AML_MAX_TABLES 32
static const u8 *g_aml_tables[AML_MAX_TABLES];
static int g_aml_table_lens[AML_MAX_TABLES];
static int g_aml_table_count;

typedef struct aml_value {
    u8 type;                    /* 0 none 1 int 2 str 3 buf 4 pkg 5 ref */
    u64 i;
    char s[64];
    u8 buf[256];
    int buf_len;
    struct aml_value *pkg;
    int pkg_len;
    int ref_obj;                /* ref: object index or -1 */
    int ref_index;              /* ref: package/buffer index or -1 */
    struct aml_value *ref_pkg;  /* ref: package element base */
} aml_value;
static aml_value g_aml_pool[384];
static int g_aml_pool_used;

typedef struct {
    const u8 *p, *end;
    char scope[AML_PATH_LEN];
    aml_value locals[8];
    aml_value args[7];
    int depth;
    int steps;
    int returned;
    int broke;
    int continued;
    aml_value retval;
} aml_ctx;

static aml_value aml_int(u64 v)
{
    aml_value r;
    for (int i = 0; i < (int)sizeof(r); i++)
        ((u8 *)&r)[i] = 0;
    r.type = 1;
    r.i = v;
    r.ref_obj = -1;
    r.ref_index = -1;
    return r;
}
static aml_value aml_none(void) { return aml_int(0); }
static u64 aml_to_int(aml_value *v)
{
    if (v->type == 1)
        return v->i;
    if (v->type == 2) {
        u64 n = 0;
        for (int i = 0; v->s[i] >= '0' && v->s[i] <= '9'; i++)
            n = n * 10 + (u64)(v->s[i] - '0');
        return n;
    }
    if (v->type == 3) {
        u64 n = 0;
        for (int i = v->buf_len - 1; i >= 0 && i >= v->buf_len - 8; i--)
            n = (n << 8) | v->buf[i];
        return n;
    }
    return 0;
}
static void aml_to_str(aml_value *v, char *out, int cap)
{
    if (v->type == 2) {
        copy_bounded(out, cap, v->s);
        return;
    }
    if (v->type == 3) {
        int n = v->buf_len < cap - 1 ? v->buf_len : cap - 1;
        for (int i = 0; i < n; i++)
            out[i] = v->buf[i] ? (char)v->buf[i] : ' ';
        out[n] = 0;
        return;
    }
    out[0] = 0;
    fmt_num(out, cap, (int)aml_to_int(v));
}

/* PkgLength: lead byte high 2 bits = extra bytes. Returns total length
 * including the PkgLength field itself, advances *pp past it. */
static int aml_pkglen(const u8 **pp, const u8 *end)
{
    const u8 *p = *pp;
    if (p >= end)
        return 0;
    int extra = p[0] >> 6;
    int len;
    if (extra == 0) {
        len = p[0] & 0x3f;
        *pp = p + 1;
    } else {
        len = p[0] & 0x0f;
        for (int i = 0; i < extra && p + 1 + i < end; i++)
            len |= (int)p[1 + i] << (4 + i * 8);
        *pp = p + 1 + extra;
    }
    return len;
}
static int aml_name_char(u8 c)
{
    return (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9');
}
/* Parse a NameString. Fills segs (up to 8, NUL separated in buf with
 * '.'), returns segment count; *prefix: 0 relative, 1 root, else the
 * number of '^' (stored negative). */
static int aml_parse_name(const u8 **pp, const u8 *end, char *buf, int cap,
                          int *prefix)
{
    const u8 *p = *pp;
    *prefix = 0;
    buf[0] = 0;
    if (p < end && *p == '\\') {
        *prefix = 1;
        p++;
    } else {
        while (p < end && *p == '^') {
            (*prefix)--;
            p++;
        }
    }
    int count = 1;
    if (p < end && *p == 0x2e) {        /* DualNamePrefix */
        count = 2;
        p++;
    } else if (p < end && *p == 0x2f) { /* MultiNamePrefix */
        p++;
        count = p < end ? *p++ : 0;
        if (count > 8)
            count = 8;
    } else if (p < end && *p == 0x00) { /* NullName */
        p++;
        *pp = p;
        return 0;
    }
    int oi = 0;
    for (int s = 0; s < count; s++) {
        if (s > 0 && oi < cap - 1)
            buf[oi++] = '.';
        int seg_start = oi;
        for (int i = 0; i < 4 && p < end; i++, p++) {
            if (oi < cap - 1)
                buf[oi++] = (char)*p;
        }
        while (oi > seg_start + 1 && buf[oi - 1] == '_')
            oi--;
    }
    buf[oi] = 0;
    *pp = p;
    return count;
}
static void aml_join_path(char *out, int cap, const char *scope,
                          const char *name)
{
    out[0] = 0;
    if (scope[0]) {
        copy_bounded(out, cap, scope);
        append_bounded(out, cap, ".");
    }
    append_bounded(out, cap, name);
}
static int aml_find_obj(const char *path)
{
    for (int i = 0; i < g_aml_obj_count; i++)
        if (seq(g_aml_objs[i].path, path))
            return i;
    return -1;
}
/* Resolve a parsed name against a scope, searching upward like ACPI. */
static int aml_resolve(const char *scope, const char *name, int prefix,
                       char *out_path, int cap)
{
    char candidate[AML_PATH_LEN];
    if (prefix == 1 || !scope[0]) {
        copy_bounded(candidate, sizeof(candidate), name);
        if (out_path)
            copy_bounded(out_path, cap, candidate);
        return aml_find_obj(candidate);
    }
    char sc[AML_PATH_LEN];
    copy_bounded(sc, sizeof(sc), scope);
    if (prefix < 0) {
        for (int i = 0; i < -prefix; i++) {
            int len = slen(sc);
            while (len > 0 && sc[len - 1] != '.')
                len--;
            sc[len > 0 ? len - 1 : 0] = 0;
        }
        aml_join_path(candidate, sizeof(candidate), sc, name);
        if (out_path)
            copy_bounded(out_path, cap, candidate);
        return aml_find_obj(candidate);
    }
    for (;;) {
        aml_join_path(candidate, sizeof(candidate), sc, name);
        int idx = aml_find_obj(candidate);
        if (idx >= 0) {
            if (out_path)
                copy_bounded(out_path, cap, candidate);
            return idx;
        }
        int len = slen(sc);
        if (len == 0)
            break;
        while (len > 0 && sc[len - 1] != '.')
            len--;
        sc[len > 0 ? len - 1 : 0] = 0;
    }
    if (out_path)
        aml_join_path(out_path, cap, scope, name);
    return -1;
}
static aml_obj *aml_add_obj(const char *path, int type)
{
    int existing = aml_find_obj(path);
    if (existing >= 0 && type != AML_OBJ_FIELD)
        return &g_aml_objs[existing];
    if (g_aml_obj_count >= AML_MAX_OBJECTS)
        return NULL;
    aml_obj *o = &g_aml_objs[g_aml_obj_count++];
    for (int i = 0; i < (int)sizeof(*o); i++)
        ((u8 *)o)[i] = 0;
    copy_bounded(o->path, AML_PATH_LEN, path);
    o->type = (u8)type;
    return o;
}

/* Forward declarations for the mutually recursive evaluator. */
static aml_value aml_eval(aml_ctx *ctx);
static aml_value aml_eval_obj(aml_ctx *ctx, int idx);
static int aml_skip_term(const u8 **pp, const u8 *end, const char *scope);
static u64 aml_field_read(aml_ctx *ctx, aml_obj *field);
static void aml_field_write(aml_ctx *ctx, aml_obj *field, u64 value);

/* Skip one term (expression) without evaluating. Returns 0 on trouble. */
static int aml_skip_term(const u8 **pp, const u8 *end, const char *scope)
{
    const u8 *p = *pp;
    if (p >= end)
        return 0;
    u8 op = *p++;
    if (op == 0x00 || op == 0x01 || op == 0xff) { *pp = p; return 1; }
    if (op == 0x0a) { *pp = p + 1; return 1; }
    if (op == 0x0b) { *pp = p + 2; return 1; }
    if (op == 0x0c) { *pp = p + 4; return 1; }
    if (op == 0x0e) { *pp = p + 8; return 1; }
    if (op == 0x0d) { while (p < end && *p) p++; *pp = p + 1; return 1; }
    if (op >= 0x60 && op <= 0x6e) { *pp = p; return 1; }
    if (op == 0x11 || op == 0x12 || op == 0x13) {  /* Buffer/Package */
        const u8 *start = p;
        int len = aml_pkglen(&p, end);
        *pp = start + len;
        return len > 0;
    }
    if (op == '\\' || op == '^' || op == 0x2e || op == 0x2f ||
        (op >= 'A' && op <= 'Z') || op == '_') {
        p--;
        char name[AML_PATH_LEN];
        int prefix;
        aml_parse_name(&p, end, name, sizeof(name), &prefix);
        int idx = aml_resolve(scope, name, prefix, NULL, 0);
        *pp = p;
        if (idx >= 0 && g_aml_objs[idx].type == AML_OBJ_METHOD) {
            for (int i = 0; i < g_aml_objs[idx].arg_count; i++)
                if (!aml_skip_term(pp, end, scope))
                    return 0;
        }
        return 1;
    }
    /* Operand counts for expression opcodes (targets count as terms). */
    int operands = -1;
    switch (op) {
    case 0x70: case 0x84: case 0x86: case 0x88: case 0x90: case 0x91:
    case 0x93: case 0x94: case 0x95:
        operands = 2; break;
    case 0x71: case 0x75: case 0x76: case 0x83: case 0x87: case 0x8e:
    case 0x92:
        operands = 1; break;
    case 0x72: case 0x73: case 0x74: case 0x77: case 0x79:
    case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
    case 0x85: case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8f:
    case 0x9a:
        operands = 3; break;
    case 0x80: case 0x81: case 0x82: case 0x96: case 0x97: case 0x98:
    case 0x99: case 0x9b:
        operands = 2; break;
    case 0x78: case 0x9c:
        operands = 4; break;
    case 0x89: {                        /* Match: pkglen + 6 terms */
        const u8 *start = p;
        int len = aml_pkglen(&p, end);
        *pp = start + len;
        return len > 0;
    }
    case 0x5b: {
        if (p >= end)
            return 0;
        u8 ext = *p++;
        switch (ext) {
        case 0x12: operands = 2; break;         /* CondRefOf */
        case 0x13: operands = 4; break;         /* CreateField */
        case 0x21: case 0x22: case 0x23: case 0x24: case 0x25:
        case 0x26: case 0x27: case 0x28: case 0x29: case 0x2a:
            operands = 1; break;
        case 0x30: case 0x33: operands = 0; break;
        case 0x31: operands = 1; break;         /* Debug (target) */
        case 0x32: operands = 3; break;         /* Fatal */
        case 0x1f: operands = 6; break;         /* LoadTable */
        case 0x20: operands = 2; break;         /* Load */
        default: return 0;
        }
        break;
    }
    default:
        return 0;
    }
    *pp = p;
    for (int i = 0; i < operands; i++)
        if (!aml_skip_term(pp, end, scope))
            return 0;
    return 1;
}

/* --- field access ------------------------------------------------------- */
#ifdef MASSANGO_HOST_TEST
static u8 g_ec_fake[256];
#endif
static int ec_wait_ibf(void)
{
    for (int i = 0; i < 100000; i++)
        if (!(inb(0x66) & 0x02))
            return 1;
    return 0;
}
static int ec_wait_obf(void)
{
    for (int i = 0; i < 100000; i++)
        if (inb(0x66) & 0x01)
            return 1;
    return 0;
}
static int ec_read_byte(int addr, u8 *out)
{
#ifdef MASSANGO_HOST_TEST
    *out = g_ec_fake[addr & 0xff];
    return 1;
#else
    if (!ec_wait_ibf())
        return 0;
    outb(0x66, 0x80);                   /* RD_EC */
    if (!ec_wait_ibf())
        return 0;
    outb(0x62, (u8)addr);
    if (!ec_wait_obf())
        return 0;
    *out = inb(0x62);
    return 1;
#endif
}
static int ec_write_byte(int addr, u8 value)
{
#ifdef MASSANGO_HOST_TEST
    g_ec_fake[addr & 0xff] = value;
    return 1;
#else
    if (!ec_wait_ibf())
        return 0;
    outb(0x66, 0x81);                   /* WR_EC */
    if (!ec_wait_ibf())
        return 0;
    outb(0x62, (u8)addr);
    if (!ec_wait_ibf())
        return 0;
    outb(0x62, value);
    return 1;
#endif
}
static u32 inw_port(u16 port)
{
    u16 v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static u32 ind_port(u16 port)
{
    u32 v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static void outw_port(u16 port, u16 v)
{
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port));
}
static void outd_port(u16 port, u32 v)
{
    __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(port));
}
/* Read/write one aligned unit in a region. width = 1/2/4/8 bytes. */
static u64 aml_region_read_unit(aml_obj *region, u64 byte_off, int width)
{
    u64 addr = region->offset + byte_off;
    switch (region->space) {
    case 0: {                           /* SystemMemory */
        volatile u8 *p = (volatile u8 *)(u64)addr;
        u64 v = 0;
        for (int i = width - 1; i >= 0; i--)
            v = (v << 8) | p[i];
        return v;
    }
    case 1:                             /* SystemIO */
        if (width == 1) return inb((u16)addr);
        if (width == 2) return inw_port((u16)addr);
        return ind_port((u16)addr);
    case 3: {                           /* EmbeddedControl */
        u64 v = 0;
        for (int i = width - 1; i >= 0; i--) {
            u8 b = 0;
            ec_read_byte((int)(byte_off + (u64)i), &b);
            v = (v << 8) | b;
        }
        return v;
    }
    case 5: {                           /* CMOS */
        u64 v = 0;
        for (int i = width - 1; i >= 0; i--) {
            outb(0x70, (u8)(byte_off + (u64)i));
            v = (v << 8) | inb(0x71);
        }
        return v;
    }
    default:                            /* PCI/SMBus/GPIO/serial: unsupported */
        return 0;
    }
}
static void aml_region_write_unit(aml_obj *region, u64 byte_off, int width,
                                  u64 value)
{
    u64 addr = region->offset + byte_off;
    switch (region->space) {
    case 0: {
        volatile u8 *p = (volatile u8 *)(u64)addr;
        for (int i = 0; i < width; i++)
            p[i] = (u8)(value >> (i * 8));
        break;
    }
    case 1:
        if (width == 1) outb((u16)addr, (u8)value);
        else if (width == 2) outw_port((u16)addr, (u16)value);
        else outd_port((u16)addr, (u32)value);
        break;
    case 3:
        for (int i = 0; i < width; i++)
            ec_write_byte((int)(byte_off + (u64)i),
                          (u8)(value >> (i * 8)));
        break;
    case 5:
        for (int i = 0; i < width; i++) {
            outb(0x70, (u8)(byte_off + (u64)i));
            outb(0x71, (u8)(value >> (i * 8)));
        }
        break;
    default:
        break;
    }
}
static int aml_access_width(int access)
{
    switch (access & 7) {
    case 2: return 2;
    case 3: return 4;
    case 4: return 8;
    default: return 1;
    }
}
static int aml_region_ensure(aml_ctx *ctx, aml_obj *region)
{
    if (region->region_ready)
        return 1;
    /* Offset/length are TermArgs evaluated in the region's scope. */
    char scope[AML_PATH_LEN];
    copy_bounded(scope, sizeof(scope), region->path);
    int len = slen(scope);
    while (len > 0 && scope[len - 1] != '.')
        len--;
    scope[len > 0 ? len - 1 : 0] = 0;
    aml_ctx sub = *ctx;
    sub.p = region->data;
    sub.end = region->data + 64;
    copy_bounded(sub.scope, sizeof(sub.scope), scope);
    sub.returned = sub.broke = sub.continued = 0;
    aml_value off = aml_eval(&sub);
    sub.p = region->data2;
    aml_value length = aml_eval(&sub);
    region->offset = aml_to_int(&off);
    region->length = aml_to_int(&length);
    region->region_ready = 1;
    return 1;
}
static u64 aml_field_read(aml_ctx *ctx, aml_obj *field)
{
    if (field->type == AML_OBJ_INDEXFIELD) {
        int idx_i = aml_find_obj(field->aux);
        int data_i = aml_find_obj(field->aux2);
        if (idx_i < 0 || data_i < 0)
            return 0;
        int byte_off = field->bit_off / 8;
        aml_field_write(ctx, &g_aml_objs[idx_i], (u64)byte_off);
        u64 raw = aml_field_read(ctx, &g_aml_objs[data_i]);
        int shift = field->bit_off % 8;
        u64 mask = field->bit_len >= 64 ? ~0ULL
                                        : ((1ULL << field->bit_len) - 1);
        return (raw >> shift) & mask;
    }
    if (field->type == AML_OBJ_BANKFIELD) {
        int bank_i = aml_find_obj(field->aux2);
        if (bank_i >= 0)
            aml_field_write(ctx, &g_aml_objs[bank_i], field->ival);
    }
    int region_i = aml_find_obj(field->aux);
    if (region_i < 0)
        return 0;
    aml_obj *region = &g_aml_objs[region_i];
    aml_region_ensure(ctx, region);
    int width = aml_access_width(field->access);
    int start_bit = field->bit_off;
    int end_bit = field->bit_off + field->bit_len;
    u64 result = 0;
    int done = 0;
    while (start_bit < end_bit && done < 64) {
        int unit_bit = (start_bit / (width * 8)) * (width * 8);
        u64 unit = aml_region_read_unit(region, (u64)(unit_bit / 8), width);
        int shift = start_bit - unit_bit;
        int take = width * 8 - shift;
        if (take > end_bit - start_bit)
            take = end_bit - start_bit;
        u64 mask = take >= 64 ? ~0ULL : ((1ULL << take) - 1);
        result |= ((unit >> shift) & mask) << done;
        done += take;
        start_bit += take;
    }
    return result;
}
static void aml_field_write(aml_ctx *ctx, aml_obj *field, u64 value)
{
    if (field->type == AML_OBJ_INDEXFIELD) {
        int idx_i = aml_find_obj(field->aux);
        int data_i = aml_find_obj(field->aux2);
        if (idx_i < 0 || data_i < 0)
            return;
        int byte_off = field->bit_off / 8;
        aml_field_write(ctx, &g_aml_objs[idx_i], (u64)byte_off);
        int shift = field->bit_off % 8;
        u64 mask = field->bit_len >= 64 ? ~0ULL
                                        : ((1ULL << field->bit_len) - 1);
        u64 raw = aml_field_read(ctx, &g_aml_objs[data_i]);
        raw = (raw & ~(mask << shift)) | ((value & mask) << shift);
        aml_field_write(ctx, &g_aml_objs[data_i], raw);
        return;
    }
    if (field->type == AML_OBJ_BANKFIELD) {
        int bank_i = aml_find_obj(field->aux2);
        if (bank_i >= 0)
            aml_field_write(ctx, &g_aml_objs[bank_i], field->ival);
    }
    int region_i = aml_find_obj(field->aux);
    if (region_i < 0)
        return;
    aml_obj *region = &g_aml_objs[region_i];
    aml_region_ensure(ctx, region);
    int width = aml_access_width(field->access);
    int start_bit = field->bit_off;
    int end_bit = field->bit_off + field->bit_len;
    int done = 0;
    while (start_bit < end_bit && done < 64) {
        int unit_bit = (start_bit / (width * 8)) * (width * 8);
        int shift = start_bit - unit_bit;
        int take = width * 8 - shift;
        if (take > end_bit - start_bit)
            take = end_bit - start_bit;
        u64 mask = take >= 64 ? ~0ULL : ((1ULL << take) - 1);
        u64 unit = aml_region_read_unit(region, (u64)(unit_bit / 8), width);
        unit = (unit & ~(mask << shift)) |
               (((value >> done) & mask) << shift);
        aml_region_write_unit(region, (u64)(unit_bit / 8), width, unit);
        done += take;
        start_bit += take;
    }
}

/* --- namespace indexing -------------------------------------------------- */
static void aml_index_terms(const u8 *p, const u8 *end, const char *scope,
                            int depth);
static void aml_index_field_list(const u8 *p, const u8 *end,
                                 const char *scope, int type,
                                 const char *aux, const char *aux2,
                                 int access, u64 bank_value)
{
    int bit_off = 0;
    while (p < end) {
        if (*p == 0x00) {               /* ReservedField */
            p++;
            int len = aml_pkglen(&p, end);
            bit_off += len;
        } else if (*p == 0x01) {        /* AccessField */
            p++;
            if (p < end)
                access = *p++;
            if (p < end)
                p++;                    /* access attrib */
        } else if (*p == 0x02) {        /* ConnectField */
            p++;
            if (p < end && *p == 0x11) {        /* buffer */
                const u8 *start = ++p;
                int len = aml_pkglen(&p, end);
                p = start + len;
            } else {
                char name[AML_PATH_LEN];
                int prefix;
                aml_parse_name(&p, end, name, sizeof(name), &prefix);
            }
        } else if (*p == 0x03) {        /* ExtendedAccessField */
            p++;
            if (p < end)
                access = *p++;
            p += 2;                     /* attrib + access length */
            if (p > end)
                p = end;
        } else if (aml_name_char(*p)) {
            char name[AML_PATH_LEN];
            int prefix;
            const u8 *save = p;
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
            if (p == save)
                break;
            int bits = aml_pkglen(&p, end);
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), scope, name);
            aml_obj *o = aml_add_obj(path, type);
            if (o) {
                copy_bounded(o->aux, AML_PATH_LEN, aux);
                copy_bounded(o->aux2, AML_PATH_LEN, aux2);
                o->access = (u8)access;
                o->bit_off = bit_off;
                o->bit_len = bits;
                o->ival = bank_value;
            }
            bit_off += bits;
        } else {
            break;
        }
    }
}
static void aml_index_terms(const u8 *p, const u8 *end, const char *scope,
                            int depth)
{
    if (depth > 24)
        return;
    while (p < end) {
        u8 op = *p;
        if (op == 0x10 || (op == 0x5b && p + 1 < end &&
                           (p[1] == 0x82 || p[1] == 0x85))) {
            /* Scope / Device / ThermalZone */
            const u8 *start = p + (op == 0x10 ? 1 : 2);
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            char child[AML_PATH_LEN];
            if (prefix == 1)
                copy_bounded(child, sizeof(child), name);
            else if (prefix < 0) {
                char sc[AML_PATH_LEN];
                copy_bounded(sc, sizeof(sc), scope);
                for (int i = 0; i < -prefix; i++) {
                    int l = slen(sc);
                    while (l > 0 && sc[l - 1] != '.')
                        l--;
                    sc[l > 0 ? l - 1 : 0] = 0;
                }
                aml_join_path(child, sizeof(child), sc, name);
            } else {
                /* Scope may reopen an existing path defined elsewhere;
                 * resolve upward so children land in the same place. */
                char resolved[AML_PATH_LEN];
                if (op == 0x10 &&
                    aml_resolve(scope, name, 0, resolved,
                                sizeof(resolved)) >= 0)
                    copy_bounded(child, sizeof(child), resolved);
                else
                    aml_join_path(child, sizeof(child), scope, name);
            }
            aml_index_terms(q, term_end < end ? term_end : end, child,
                            depth + 1);
            p = term_end;
        } else if (op == 0x5b && p + 1 < end &&
                   (p[1] == 0x83 || p[1] == 0x84)) {
            /* Processor / PowerResource: name + fixed bytes + terms */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            q += p[1] == 0x83 ? 6 : 3;
            char child[AML_PATH_LEN];
            aml_join_path(child, sizeof(child), scope, name);
            aml_index_terms(q, term_end < end ? term_end : end, child,
                            depth + 1);
            p = term_end;
        } else if (op == 0x14) {        /* Method */
            const u8 *start = p + 1;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            int flags = q < end ? *q++ : 0;
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), scope, name);
            aml_obj *o = aml_add_obj(path, AML_OBJ_METHOD);
            if (o) {
                o->arg_count = (u8)(flags & 7);
                o->data = q;
                o->data_len = (int)(term_end - q);
            }
            p = term_end;
        } else if (op == 0x08) {        /* Name */
            p++;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), scope, name);
            aml_obj *o = aml_add_obj(path, AML_OBJ_NAME);
            if (o) {
                o->data = p;
                o->data_len = 0;
            }
            if (!aml_skip_term(&p, end, scope))
                return;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x80) {
            /* OperationRegion: name, space, offset, length */
            p += 2;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
            int space = p < end ? *p++ : 0;
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), scope, name);
            aml_obj *o = aml_add_obj(path, AML_OBJ_REGION);
            const u8 *offset_term = p;
            if (!aml_skip_term(&p, end, scope))
                return;
            const u8 *length_term = p;
            if (!aml_skip_term(&p, end, scope))
                return;
            if (o) {
                o->space = (u8)space;
                o->data = offset_term;
                o->data2 = length_term;
            }
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x81) {
            /* Field: pkglen, region name, access, fields */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            char region_path[AML_PATH_LEN];
            aml_resolve(scope, name, prefix, region_path,
                        sizeof(region_path));
            int access = q < end ? *q++ : 1;
            aml_index_field_list(q, term_end < end ? term_end : end, scope,
                                 AML_OBJ_FIELD, region_path, "", access, 0);
            p = term_end;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x86) {
            /* IndexField: pkglen, index, data, access, fields */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN], index_path[AML_PATH_LEN],
                data_path[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            aml_resolve(scope, name, prefix, index_path,
                        sizeof(index_path));
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            aml_resolve(scope, name, prefix, data_path, sizeof(data_path));
            int access = q < end ? *q++ : 1;
            aml_index_field_list(q, term_end < end ? term_end : end, scope,
                                 AML_OBJ_INDEXFIELD, index_path, data_path,
                                 access, 0);
            p = term_end;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x87) {
            /* BankField: pkglen, region, bank name, bank value, access */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            char name[AML_PATH_LEN], region_path[AML_PATH_LEN],
                bank_path[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            aml_resolve(scope, name, prefix, region_path,
                        sizeof(region_path));
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            aml_resolve(scope, name, prefix, bank_path, sizeof(bank_path));
            const u8 *value_term = q;
            if (!aml_skip_term(&q, end, scope))
                return;
            int access = q < end ? *q++ : 1;
            /* Bank value is usually an integer literal. */
            u64 bank_value = 0;
            if (value_term < end && value_term[0] == 0x0a)
                bank_value = value_term[1];
            else if (value_term < end && value_term[0] == 0x01)
                bank_value = 1;
            aml_index_field_list(q, term_end < end ? term_end : end, scope,
                                 AML_OBJ_BANKFIELD, region_path, bank_path,
                                 access, bank_value);
            p = term_end;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x01) {
            /* Mutex: pkglen, name, sync byte */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&q, end, name, sizeof(name), &prefix);
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), scope, name);
            aml_obj *o = aml_add_obj(path, AML_OBJ_NAME);
            if (o) {
                o->data = NULL;
                o->ival = 0;
            }
            p = start + len;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x02) {
            /* Event: pkglen, name */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            p = start + len;
        } else if (op == 0x5b && p + 1 < end && p[1] == 0x88) {
            /* DataRegion: pkglen, name, 3 strings */
            const u8 *start = p + 2;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            p = start + len;
        } else if (op == 0x06) {        /* Alias: name, name */
            p++;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
        } else if (op == 0x15) {        /* External: name, type, argc */
            p++;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&p, end, name, sizeof(name), &prefix);
            p += 2;
        } else if (op == 0xa0 || op == 0xa1) {
            /* If/Else at namespace level: index both branches; the
             * definitions are usually guarded by OS checks and having
             * both indexed is safer than missing the battery. */
            const u8 *start = p + 1;
            const u8 *q = start;
            int len = aml_pkglen(&q, end);
            const u8 *term_end = start + len;
            if (op == 0xa0)
                aml_skip_term(&q, end, scope);  /* predicate */
            aml_index_terms(q, term_end < end ? term_end : end, scope,
                            depth + 1);
            p = term_end;
        } else if (op == 0xa3) {        /* Noop */
            p++;
        } else {
            /* Unknown namespace term: stop indexing this table rather
             * than desynchronize. Battery objects are usually early. */
            g_aml_error = op;
            return;
        }
    }
}
static int g_aml_ini_done;
static void aml_init(void)
{
    if (g_aml_ready)
        return;
    g_aml_ready = 1;
    /* DSDT first: it holds the battery/EC devices; SSDTs must not
     * fill the object table before it is indexed. */
    for (int pass = 0; pass < 2; pass++)
        for (int t = 0; t < g_aml_table_count; t++) {
            const u8 *table = g_aml_tables[t];
            int len = g_aml_table_lens[t];
            int is_dsdt = len > 36 && table[0] == 'D' &&
                          table[1] == 'S' && table[2] == 'D' &&
                          table[3] == 'T';
            if ((pass == 0) != is_dsdt)
                continue;
            if (len > 36)
                aml_index_terms(table + 36, table + len, "", 0);
        }
}

/* --- evaluation ---------------------------------------------------------- */
typedef struct {
    int kind;                   /* 0 none 1 local 2 arg 3 obj 4 index */
    int index;                  /* local/arg number or object index */
    aml_value base;             /* index: container */
    int elem;                   /* index: element */
} aml_target;
static aml_value aml_deref(aml_ctx *ctx, aml_value *v)
{
    if (v->type != 5)
        return *v;
    if (v->ref_pkg && v->ref_index >= 0)
        return v->ref_pkg[v->ref_index];
    if (v->ref_obj >= 0)
        return aml_eval_obj(ctx, v->ref_obj);
    return aml_none();
}
static void aml_store_target(aml_ctx *ctx, aml_target *t, aml_value *v)
{
    aml_value val = aml_deref(ctx, v);
    switch (t->kind) {
    case 1: ctx->locals[t->index] = val; break;
    case 2: ctx->args[t->index] = val; break;
    case 3: {
        aml_obj *o = &g_aml_objs[t->index];
        if (o->type == AML_OBJ_FIELD || o->type == AML_OBJ_INDEXFIELD ||
            o->type == AML_OBJ_BANKFIELD)
            aml_field_write(ctx, o, aml_to_int(&val));
        else if (o->type == AML_OBJ_NAME) {
            o->ival = aml_to_int(&val);
            o->data = NULL;             /* now a plain integer */
        }
        break;
    }
    case 4: {
        aml_value *base = &t->base;
        if (base->type == 4 && base->pkg && t->elem < base->pkg_len)
            base->pkg[t->elem] = val;
        else if (base->type == 3 && t->elem < base->buf_len)
            base->buf[t->elem] = (u8)aml_to_int(&val);
        break;
    }
    default:
        break;
    }
}
static aml_value aml_load_target(aml_ctx *ctx, aml_target *t)
{
    switch (t->kind) {
    case 1: return ctx->locals[t->index];
    case 2: return ctx->args[t->index];
    case 3: return aml_eval_obj(ctx, t->index);
    case 4: {
        aml_value *base = &t->base;
        if (base->type == 4 && base->pkg && t->elem < base->pkg_len)
            return base->pkg[t->elem];
        if (base->type == 3 && t->elem < base->buf_len)
            return aml_int(base->buf[t->elem]);
        if (base->type == 2 && t->elem < slen(base->s))
            return aml_int((u8)base->s[t->elem]);
        return aml_none();
    }
    default:
        return aml_none();
    }
}
/* Parse a SuperName/Target. */
static aml_target aml_parse_target(aml_ctx *ctx)
{
    aml_target t;
    t.kind = 0;
    t.index = -1;
    t.elem = -1;
    t.base = aml_none();
    if (ctx->p >= ctx->end)
        return t;
    u8 op = *ctx->p;
    if (op == 0x00) {                   /* NullName target */
        ctx->p++;
        return t;
    }
    if (op >= 0x60 && op <= 0x67) {
        ctx->p++;
        t.kind = 1;
        t.index = op - 0x60;
        return t;
    }
    if (op >= 0x68 && op <= 0x6e) {
        ctx->p++;
        t.kind = 2;
        t.index = op - 0x68;
        return t;
    }
    if (op == 0x88) {                   /* Index(source, index, target) */
        ctx->p++;
        aml_value base = aml_eval(ctx);
        aml_value idx = aml_eval(ctx);
        aml_target inner = aml_parse_target(ctx);
        t.kind = 4;
        t.base = aml_deref(ctx, &base);
        t.elem = (int)aml_to_int(&idx);
        if (inner.kind) {
            aml_value ref = aml_none();
            ref.type = 5;
            ref.ref_index = t.elem;
            ref.ref_pkg = t.base.type == 4 ? t.base.pkg : NULL;
            ref.ref_obj = -1;
            aml_store_target(ctx, &inner, &ref);
        }
        return t;
    }
    if (op == 0x83) {                   /* DerefOf */
        ctx->p++;
        aml_value v = aml_eval(ctx);
        if (v.type == 5 && v.ref_obj >= 0) {
            t.kind = 3;
            t.index = v.ref_obj;
        } else if (v.type == 5 && v.ref_pkg) {
            t.kind = 4;
            t.base.type = 4;
            t.base.pkg = v.ref_pkg;
            t.base.pkg_len = v.ref_index + 1;
            t.elem = v.ref_index;
        }
        return t;
    }
    if (op == 0x5b && ctx->p + 1 < ctx->end && ctx->p[1] == 0x31) {
        ctx->p += 2;                    /* Debug */
        return t;
    }
    /* NameString */
    char name[AML_PATH_LEN];
    int prefix;
    aml_parse_name(&ctx->p, ctx->end, name, sizeof(name), &prefix);
    int idx = aml_resolve(ctx->scope, name, prefix, NULL, 0);
    if (idx >= 0) {
        t.kind = 3;
        t.index = idx;
    }
    return t;
}
static aml_value aml_call_method(aml_ctx *ctx, int idx, aml_value *argv,
                                 int argc)
{
    aml_obj *o = &g_aml_objs[idx];
    if (ctx->depth > 24)
        return aml_none();
    aml_ctx sub;
    sub.p = o->data;
    sub.end = o->data + o->data_len;
    /* Method scope = parent path of the method. */
    copy_bounded(sub.scope, sizeof(sub.scope), o->path);
    int len = slen(sub.scope);
    while (len > 0 && sub.scope[len - 1] != '.')
        len--;
    sub.scope[len > 0 ? len - 1 : 0] = 0;
    for (int i = 0; i < 8; i++)
        sub.locals[i] = aml_none();
    for (int i = 0; i < 7; i++)
        sub.args[i] = i < argc ? argv[i] : aml_none();
    sub.depth = ctx->depth + 1;
    sub.steps = 0;
    sub.returned = sub.broke = sub.continued = 0;
    sub.retval = aml_none();
    while (sub.p < sub.end && !sub.returned) {
        if (++sub.steps > 200000) {
            g_aml_error = 0x100;
            copy_bounded(g_aml_error_path, AML_PATH_LEN, o->path);
            break;
        }
        aml_eval(&sub);
    }
    ctx->steps += sub.steps;
    return sub.retval;
}
static aml_value aml_eval_obj(aml_ctx *ctx, int idx)
{
    aml_obj *o = &g_aml_objs[idx];
    switch (o->type) {
    case AML_OBJ_METHOD: {
        aml_value argv[7];
        for (int i = 0; i < o->arg_count && i < 7; i++)
            argv[i] = aml_eval(ctx);
        return aml_call_method(ctx, idx, argv, o->arg_count);
    }
    case AML_OBJ_FIELD:
    case AML_OBJ_INDEXFIELD:
    case AML_OBJ_BANKFIELD:
        return aml_int(aml_field_read(ctx, o));
    case AML_OBJ_REGION: {
        aml_value r = aml_none();
        r.type = 5;
        r.ref_obj = idx;
        return r;
    }
    default: {                          /* Name */
        if (!o->data)
            return aml_int(o->ival);
        aml_ctx sub = *ctx;
        sub.p = o->data;
        sub.end = o->data + 4096;
        /* Name data resolves in the defining scope. */
        copy_bounded(sub.scope, sizeof(sub.scope), o->path);
        int len = slen(sub.scope);
        while (len > 0 && sub.scope[len - 1] != '.')
            len--;
        sub.scope[len > 0 ? len - 1 : 0] = 0;
        sub.returned = sub.broke = sub.continued = 0;
        return aml_eval(&sub);
    }
    }
}
static aml_value aml_binary(aml_ctx *ctx, int op)
{
    aml_value a = aml_eval(ctx);
    aml_value b = aml_eval(ctx);
    int has_target = !(op == 0x90 || op == 0x91 || op == 0x93 ||
                       op == 0x94 || op == 0x95);
    aml_target t;
    t.kind = 0;
    if (has_target)
        t = aml_parse_target(ctx);
    a = aml_deref(ctx, &a);
    b = aml_deref(ctx, &b);
    u64 x = aml_to_int(&a), y = aml_to_int(&b);
    u64 r = 0;
    switch (op) {
    case 0x72: r = x + y; break;
    case 0x74: r = x - y; break;
    case 0x77: r = x * y; break;
    case 0x85: r = y ? x % y : 0; break;
    case 0x79: r = y >= 64 ? 0 : x << y; break;
    case 0x7a: r = y >= 64 ? 0 : x >> y; break;
    case 0x7b: r = x & y; break;
    case 0x7c: r = ~(x & y); break;
    case 0x7d: r = x | y; break;
    case 0x7e: r = ~(x | y); break;
    case 0x7f: r = x ^ y; break;
    case 0x90: r = (x && y) ? 1 : 0; break;
    case 0x91: r = (x || y) ? 1 : 0; break;
    case 0x93:
        if (a.type == 2 && b.type == 2)
            r = seq(a.s, b.s) ? 1 : 0;
        else
            r = x == y ? 1 : 0;
        break;
    case 0x94: r = x > y ? 1 : 0; break;
    case 0x95: r = x < y ? 1 : 0; break;
    }
    aml_value result = aml_int(r);
    if (has_target)
        aml_store_target(ctx, &t, &result);
    return result;
}
static aml_value aml_eval(aml_ctx *ctx)
{
    if (ctx->p >= ctx->end || ctx->returned)
        return aml_none();
    if (++ctx->steps > 400000) {
        g_aml_error = 0x101;
        ctx->p = ctx->end;
        return aml_none();
    }
    u8 op = *ctx->p++;
    switch (op) {
    case 0x00: return aml_int(0);
    case 0x01: return aml_int(1);
    case 0xff: return aml_int(~0ULL);
    case 0x0a: { u64 v = ctx->p < ctx->end ? *ctx->p++ : 0; return aml_int(v); }
    case 0x0b: {
        u64 v = 0;
        for (int i = 0; i < 2 && ctx->p < ctx->end; i++)
            v |= (u64)*ctx->p++ << (i * 8);
        return aml_int(v);
    }
    case 0x0c: {
        u64 v = 0;
        for (int i = 0; i < 4 && ctx->p < ctx->end; i++)
            v |= (u64)*ctx->p++ << (i * 8);
        return aml_int(v);
    }
    case 0x0e: {
        u64 v = 0;
        for (int i = 0; i < 8 && ctx->p < ctx->end; i++)
            v |= (u64)*ctx->p++ << (i * 8);
        return aml_int(v);
    }
    case 0x0d: {
        aml_value r = aml_none();
        r.type = 2;
        int i = 0;
        while (ctx->p < ctx->end && *ctx->p) {
            if (i < 63)
                r.s[i++] = (char)*ctx->p;
            ctx->p++;
        }
        ctx->p++;                       /* NUL */
        r.s[i] = 0;
        return r;
    }
    case 0x11: {                        /* Buffer */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        const u8 *term_end = start + len;
        aml_value size = aml_eval(ctx);
        int want = (int)aml_to_int(&size);
        aml_value r = aml_none();
        r.type = 3;
        int avail = (int)(term_end - ctx->p);
        int n = avail < 256 ? avail : 256;
        for (int i = 0; i < n; i++)
            r.buf[i] = ctx->p[i];
        r.buf_len = want > 0 && want < 256 ? want : n;
        if (r.buf_len > n)
            for (int i = n; i < r.buf_len; i++)
                r.buf[i] = 0;
        ctx->p = term_end;
        return r;
    }
    case 0x12: case 0x13: {             /* Package / VarPackage */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        const u8 *term_end = start + len;
        int count;
        if (op == 0x12)
            count = ctx->p < ctx->end ? *ctx->p++ : 0;
        else {
            aml_value c = aml_eval(ctx);
            count = (int)aml_to_int(&c);
        }
        if (count < 0) count = 0;
        if (count > 64) count = 64;
        aml_value r = aml_none();
        r.type = 4;
        if (g_aml_pool_used + count > 384)
            count = 384 - g_aml_pool_used;
        r.pkg = &g_aml_pool[g_aml_pool_used];
        g_aml_pool_used += count;
        r.pkg_len = count;
        for (int i = 0; i < count; i++)
            r.pkg[i] = aml_none();
        for (int i = 0; i < count && ctx->p < term_end; i++)
            r.pkg[i] = aml_eval(ctx);
        ctx->p = term_end;
        return r;
    }
    case 0xa3: return aml_none();       /* Noop */
    case 0xa4: {                        /* Return */
        ctx->retval = aml_eval(ctx);
        ctx->returned = 1;
        return ctx->retval;
    }
    case 0xa5: ctx->broke = 1; return aml_none();
    case 0x9d: ctx->continued = 1; return aml_none();
    case 0xa0: {                        /* If */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        const u8 *term_end = start + len;
        aml_value pred = aml_eval(ctx);
        int take = aml_to_int(&pred) != 0;
        const u8 *save_end = ctx->end;
        if (take) {
            ctx->end = term_end;
            while (ctx->p < ctx->end && !ctx->returned && !ctx->broke &&
                   !ctx->continued)
                aml_eval(ctx);
            ctx->end = save_end;
        }
        ctx->p = term_end;
        /* Else follows immediately when present. */
        if (ctx->p < ctx->end && *ctx->p == 0xa1) {
            ctx->p++;
            const u8 *estart = ctx->p;
            int elen = aml_pkglen(&ctx->p, ctx->end);
            const u8 *eend = estart + elen;
            if (!take && !ctx->returned && !ctx->broke &&
                !ctx->continued) {
                ctx->end = eend;
                while (ctx->p < ctx->end && !ctx->returned &&
                       !ctx->broke && !ctx->continued)
                    aml_eval(ctx);
                ctx->end = save_end;
            }
            ctx->p = eend;
        }
        return aml_none();
    }
    case 0xa1: {                        /* stray Else: skip */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        ctx->p = start + len;
        return aml_none();
    }
    case 0xa2: {                        /* While */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        const u8 *term_end = start + len;
        const u8 *pred_start = ctx->p;
        const u8 *save_end = ctx->end;
        for (int iter = 0; iter < 100000; iter++) {
            ctx->p = pred_start;
            ctx->end = term_end;
            aml_value pred = aml_eval(ctx);
            if (!aml_to_int(&pred) || ctx->returned)
                break;
            while (ctx->p < term_end && !ctx->returned && !ctx->broke &&
                   !ctx->continued)
                aml_eval(ctx);
            if (ctx->broke || ctx->returned) {
                ctx->broke = 0;
                break;
            }
            ctx->continued = 0;
        }
        ctx->end = save_end;
        ctx->p = term_end;
        return aml_none();
    }
    case 0x70: {                        /* Store */
        aml_value v = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        aml_store_target(ctx, &t, &v);
        return aml_deref(ctx, &v);
    }
    case 0x71: {                        /* RefOf */
        aml_target t = aml_parse_target(ctx);
        aml_value r = aml_none();
        r.type = 5;
        r.ref_obj = t.kind == 3 ? t.index : -1;
        r.ref_index = t.kind == 4 ? t.elem : -1;
        r.ref_pkg = t.kind == 4 && t.base.type == 4 ? t.base.pkg : NULL;
        return r;
    }
    case 0x72: case 0x74: case 0x77: case 0x79: case 0x7a: case 0x7b:
    case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x85: case 0x90:
    case 0x91: case 0x93: case 0x94: case 0x95: {
        /* Binary ops may have a target operand after the two sources
         * (Add(a,b,target) form is actually only in old AML; modern
         * encoding has no target except Divide/Index/Mid). */
        return aml_binary(ctx, op);
    }
    case 0x73: case 0x84: {             /* Concat / ConcatRes */
        aml_value a = aml_eval(ctx);
        aml_value b = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        a = aml_deref(ctx, &a);
        b = aml_deref(ctx, &b);
        aml_value r = aml_none();
        if (a.type == 2 || b.type == 2) {
            char sa[64], sb[64];
            aml_to_str(&a, sa, sizeof(sa));
            aml_to_str(&b, sb, sizeof(sb));
            r.type = 2;
            copy_bounded(r.s, sizeof(r.s), sa);
            append_bounded(r.s, sizeof(r.s), sb);
        } else {
            r.type = 3;
            int n = 0;
            if (a.type == 3)
                for (int i = 0; i < a.buf_len && n < 256; i++)
                    r.buf[n++] = a.buf[i];
            if (b.type == 3)
                for (int i = 0; i < b.buf_len && n < 256; i++)
                    r.buf[n++] = b.buf[i];
            r.buf_len = n;
        }
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x75: case 0x76: {             /* Increment / Decrement */
        aml_target t = aml_parse_target(ctx);
        aml_value v = aml_load_target(ctx, &t);
        u64 n = aml_to_int(&v) + (op == 0x75 ? 1 : (u64)-1);
        aml_value r = aml_int(n);
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x78: {                        /* Divide(a,b,rem,quot) */
        aml_value a = aml_eval(ctx);
        aml_value b = aml_eval(ctx);
        aml_target rem = aml_parse_target(ctx);
        aml_target quot = aml_parse_target(ctx);
        u64 x = aml_to_int(&a), y = aml_to_int(&b);
        aml_value rv = aml_int(y ? x % y : 0);
        aml_value qv = aml_int(y ? x / y : 0);
        aml_store_target(ctx, &rem, &rv);
        aml_store_target(ctx, &quot, &qv);
        return qv;
    }
    case 0x80: {                        /* Not */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        aml_value r = aml_int(~aml_to_int(&a));
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x81: case 0x82: {             /* FindSetLeft/RightBit */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        u64 x = aml_to_int(&a);
        int pos = 0;
        if (x) {
            if (op == 0x81) {
                for (int i = 63; i >= 0; i--)
                    if (x & (1ULL << i)) { pos = i + 1; break; }
            } else {
                for (int i = 0; i < 64; i++)
                    if (x & (1ULL << i)) { pos = i + 1; break; }
            }
        }
        aml_value r = aml_int((u64)pos);
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x83: {                        /* DerefOf */
        aml_value v = aml_eval(ctx);
        return aml_deref(ctx, &v);
    }
    case 0x86: {                        /* Notify: no-op */
        aml_eval(ctx);
        aml_eval(ctx);
        return aml_none();
    }
    case 0x87: {                        /* SizeOf */
        aml_value v = aml_eval(ctx);
        v = aml_deref(ctx, &v);
        if (v.type == 2) return aml_int((u64)slen(v.s));
        if (v.type == 3) return aml_int((u64)v.buf_len);
        if (v.type == 4) return aml_int((u64)v.pkg_len);
        return aml_int(0);
    }
    case 0x88: {                        /* Index */
        ctx->p--;                       /* reparse as target */
        aml_target t = aml_parse_target(ctx);
        aml_value r = aml_none();
        r.type = 5;
        r.ref_index = t.elem;
        r.ref_pkg = t.base.type == 4 ? t.base.pkg : NULL;
        r.ref_obj = -1;
        if (t.base.type == 3 || t.base.type == 2)
            return aml_load_target(ctx, &t);
        return r;
    }
    case 0x89: {                        /* Match: pkglen + 6 terms */
        const u8 *start = ctx->p;
        int len = aml_pkglen(&ctx->p, ctx->end);
        ctx->p = start + len;
        return aml_int(~0ULL);
    }
    case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8f: {
        /* CreateDWord/Word/Byte/Bit/QWordField(buf, index, name):
         * register a dynamic field object pointing into the buffer
         * variable so later reads/writes hit the same bytes. The
         * buffer must live in a Local/Arg/Name we can find again;
         * simplest correct-enough model: copy semantics via a
         * dedicated object whose ival holds the extracted value and
         * writes update it (firmware usually reads it right after). */
        aml_value buf = aml_eval(ctx);
        aml_value idx = aml_eval(ctx);
        char name[AML_PATH_LEN];
        int prefix;
        aml_parse_name(&ctx->p, ctx->end, name, sizeof(name), &prefix);
        char path[AML_PATH_LEN];
        aml_join_path(path, sizeof(path), ctx->scope, name);
        buf = aml_deref(ctx, &buf);
        int byte_off = (int)aml_to_int(&idx);
        int bits = op == 0x8a ? 32 : op == 0x8b ? 16 : op == 0x8c ? 8
                   : op == 0x8d ? 1 : 64;
        u64 v = 0;
        if (buf.type == 3) {
            int bit_off = op == 0x8d ? byte_off : byte_off * 8;
            for (int i = bits - 1; i >= 0; i--) {
                int b = bit_off + i;
                int bit = (b / 8 < buf.buf_len)
                              ? (buf.buf[b / 8] >> (b % 8)) & 1 : 0;
                v = (v << 1) | (u64)bit;
            }
        }
        aml_obj *o = aml_add_obj(path, AML_OBJ_NAME);
        if (o) {
            o->data = NULL;
            o->ival = v;
        }
        return aml_none();
    }
    case 0x8e: {                        /* ObjectType */
        aml_value v = aml_eval(ctx);
        v = aml_deref(ctx, &v);
        return aml_int(v.type == 1 ? 1 : v.type == 2 ? 2 : v.type == 3
                           ? 3 : v.type == 4 ? 4 : 0);
    }
    case 0x92: {                        /* LNot */
        aml_value a = aml_eval(ctx);
        return aml_int(aml_to_int(&a) ? 0 : 1);
    }
    case 0x96: {                        /* ToBuffer */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        a = aml_deref(ctx, &a);
        aml_value r = aml_none();
        r.type = 3;
        if (a.type == 3) {
            r = a;
        } else if (a.type == 2) {
            int n = slen(a.s);
            for (int i = 0; i < n && i < 255; i++)
                r.buf[i] = (u8)a.s[i];
            r.buf_len = n < 255 ? n + 1 : 255;
        } else {
            u64 x = aml_to_int(&a);
            for (int i = 0; i < 8; i++)
                r.buf[i] = (u8)(x >> (i * 8));
            r.buf_len = 8;
        }
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x97: case 0x98: {             /* ToDecimal/HexString */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        aml_value r = aml_none();
        r.type = 2;
        if (op == 0x97) {
            r.s[0] = 0;
            fmt_num(r.s, sizeof(r.s), (int)aml_to_int(&a));
        } else {
            copy_bounded(r.s, sizeof(r.s), "0x");
            fmt_hex(r.s, sizeof(r.s), (int)aml_to_int(&a), 8);
        }
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x99: {                        /* ToInteger */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        aml_value r = aml_int(aml_to_int(&a));
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x9a: {                        /* ToString(source, length, target) */
        aml_value a = aml_eval(ctx);
        aml_eval(ctx);                  /* length */
        aml_target t = aml_parse_target(ctx);
        a = aml_deref(ctx, &a);
        aml_value r = aml_none();
        r.type = 2;
        aml_to_str(&a, r.s, sizeof(r.s));
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x9b: {                        /* CopyObject */
        aml_value a = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        aml_store_target(ctx, &t, &a);
        return a;
    }
    case 0x9c: {                        /* Mid(source, index, length, target) */
        aml_value a = aml_eval(ctx);
        aml_value idx = aml_eval(ctx);
        aml_value lenv = aml_eval(ctx);
        aml_target t = aml_parse_target(ctx);
        a = aml_deref(ctx, &a);
        int from = (int)aml_to_int(&idx);
        int n = (int)aml_to_int(&lenv);
        aml_value r = aml_none();
        if (a.type == 2) {
            r.type = 2;
            int sl = slen(a.s), oi = 0;
            for (int i = from; i < sl && oi < n && oi < 63; i++)
                r.s[oi++] = a.s[i];
            r.s[oi] = 0;
        } else if (a.type == 3) {
            r.type = 3;
            int oi = 0;
            for (int i = from; i < a.buf_len && oi < n && oi < 256; i++)
                r.buf[oi++] = a.buf[i];
            r.buf_len = oi;
        }
        aml_store_target(ctx, &t, &r);
        return r;
    }
    case 0x5b: {
        if (ctx->p >= ctx->end)
            return aml_none();
        u8 ext = *ctx->p++;
        switch (ext) {
        case 0x12: {                    /* CondRefOf(name, target) */
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&ctx->p, ctx->end, name, sizeof(name), &prefix);
            int idx = aml_resolve(ctx->scope, name, prefix, NULL, 0);
            aml_target t = aml_parse_target(ctx);
            if (idx >= 0) {
                aml_value ref = aml_none();
                ref.type = 5;
                ref.ref_obj = idx;
                aml_store_target(ctx, &t, &ref);
                return aml_int(1);
            }
            return aml_int(0);
        }
        case 0x13: {                    /* CreateField(buf,bitidx,bits,name) */
            aml_value buf = aml_eval(ctx);
            aml_value bitidx = aml_eval(ctx);
            aml_value bitsv = aml_eval(ctx);
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&ctx->p, ctx->end, name, sizeof(name), &prefix);
            char path[AML_PATH_LEN];
            aml_join_path(path, sizeof(path), ctx->scope, name);
            buf = aml_deref(ctx, &buf);
            int bit_off = (int)aml_to_int(&bitidx);
            int bits = (int)aml_to_int(&bitsv);
            if (bits > 64) bits = 64;
            u64 v = 0;
            if (buf.type == 3)
                for (int i = bits - 1; i >= 0; i--) {
                    int b = bit_off + i;
                    int bit = (b / 8 < buf.buf_len)
                                  ? (buf.buf[b / 8] >> (b % 8)) & 1 : 0;
                    v = (v << 1) | (u64)bit;
                }
            aml_obj *o = aml_add_obj(path, AML_OBJ_NAME);
            if (o) {
                o->data = NULL;
                o->ival = v;
            }
            return aml_none();
        }
        case 0x21: {                    /* Stall(us) */
            aml_value a = aml_eval(ctx);
            u64 us = aml_to_int(&a);
            if (us > 100000) us = 100000;
            if (g_st)
                BS_FN(g_st, 248, efi_stall)(us);
            return aml_none();
        }
        case 0x22: {                    /* Sleep(ms) */
            aml_value a = aml_eval(ctx);
            u64 ms = aml_to_int(&a);
            if (ms > 5000) ms = 5000;
            stall_ms(ms);
            return aml_none();
        }
        case 0x23: {                    /* Acquire(mutex, timeout) */
            aml_eval(ctx);
            aml_eval(ctx);
            return aml_int(0);          /* acquired (single-threaded) */
        }
        case 0x24: case 0x26: case 0x27: case 0x2a:
            aml_eval(ctx);              /* Signal/Reset/Release/Unload */
            return aml_none();
        case 0x25:                      /* Wait(event, timeout) */
            aml_eval(ctx);
            aml_eval(ctx);
            return aml_int(0);
        case 0x28: {                    /* FromBCD */
            aml_value a = aml_eval(ctx);
            aml_target t = aml_parse_target(ctx);
            u64 x = aml_to_int(&a), r = 0, mul = 1;
            while (x) {
                r += (x & 0xf) * mul;
                mul *= 10;
                x >>= 4;
            }
            aml_value rv = aml_int(r);
            aml_store_target(ctx, &t, &rv);
            return rv;
        }
        case 0x29: {                    /* ToBCD */
            aml_value a = aml_eval(ctx);
            aml_target t = aml_parse_target(ctx);
            u64 x = aml_to_int(&a), r = 0;
            int shift = 0;
            while (x) {
                r |= (x % 10) << shift;
                shift += 4;
                x /= 10;
            }
            aml_value rv = aml_int(r);
            aml_store_target(ctx, &t, &rv);
            return rv;
        }
        case 0x30: return aml_int(2);   /* Revision */
        case 0x31: {                    /* Debug target: sink */
            aml_target t = aml_parse_target(ctx);
            (void)t;
            return aml_none();
        }
        case 0x32:                      /* Fatal */
            aml_eval(ctx);
            aml_eval(ctx);
            aml_eval(ctx);
            return aml_none();
        case 0x33: {                    /* Timer: 100ns units */
            u64 ms = g_tsc_per_ms ? read_tsc() / g_tsc_per_ms : 0;
            return aml_int(ms * 10000);
        }
        case 0x1f:                      /* LoadTable: 6 terms, no-op */
            for (int i = 0; i < 6; i++)
                aml_eval(ctx);
            return aml_none();
        case 0x20:                      /* Load */
            aml_eval(ctx);
            aml_parse_target(ctx);
            return aml_none();
        default:
            g_aml_error = 0x5b00 | ext;
            ctx->p = ctx->end;
            return aml_none();
        }
    }
    default:
        if (op >= 0x60 && op <= 0x67)
            return ctx->locals[op - 0x60];
        if (op >= 0x68 && op <= 0x6e)
            return ctx->args[op - 0x68];
        if (op == '\\' || op == '^' || op == 0x2e || op == 0x2f ||
            (op >= 'A' && op <= 'Z') || op == '_') {
            ctx->p--;
            char name[AML_PATH_LEN];
            int prefix;
            aml_parse_name(&ctx->p, ctx->end, name, sizeof(name), &prefix);
            char path[AML_PATH_LEN];
            int idx = aml_resolve(ctx->scope, name, prefix, path,
                                  sizeof(path));
            if (idx < 0 && seq(name, "_OSI")) {
                /* Predefined: claim a modern Windows so firmware
                 * enables its full EC/battery paths. */
                aml_value a = aml_eval(ctx);
                a = aml_deref(ctx, &a);
                int yes = a.type == 2 &&
                          (starts(a.s, "Windows") ||
                           seq(a.s, "Darwin"));
                return aml_int(yes ? 1 : 0);
            }
            if (idx < 0 && seq(name, "_REV"))
                return aml_int(2);
            if (idx < 0) {
                g_aml_error = 0x200;
                copy_bounded(g_aml_error_path, AML_PATH_LEN, path);
                return aml_none();
            }
            return aml_eval_obj(ctx, idx);
        }
        g_aml_error = op;
        ctx->p = ctx->end;
        return aml_none();
    }
}
/* Evaluate a named object/method by full path with integer args. */
static int aml_eval_path(const char *path, const u64 *argv, int argc,
                         aml_value *out)
{
    aml_init();
    int idx = aml_find_obj(path);
    if (idx < 0)
        return 0;
    g_aml_pool_used = 0;
    aml_ctx ctx;
    ctx.p = NULL;
    ctx.end = NULL;
    copy_bounded(ctx.scope, sizeof(ctx.scope), path);
    int len = slen(ctx.scope);
    while (len > 0 && ctx.scope[len - 1] != '.')
        len--;
    ctx.scope[len > 0 ? len - 1 : 0] = 0;
    for (int i = 0; i < 8; i++)
        ctx.locals[i] = aml_none();
    for (int i = 0; i < 7; i++)
        ctx.args[i] = aml_none();
    ctx.depth = 0;
    ctx.steps = 0;
    ctx.returned = ctx.broke = ctx.continued = 0;
    ctx.retval = aml_none();
    if (g_aml_objs[idx].type == AML_OBJ_METHOD) {
        aml_value args[7];
        for (int i = 0; i < 7; i++)
            args[i] = aml_int(i < argc ? argv[i] : 0);
        *out = aml_call_method(&ctx, idx, args, argc);
    } else {
        *out = aml_eval_obj(&ctx, idx);
    }
    return 1;
}
/* EISAID encoding for _HID integer comparison ("PNP0C0A" etc). */
static u32 aml_eisaid(const char *id)
{
    u32 v = 0;
    v |= (u32)(id[0] - 0x40) << 26;
    v |= (u32)(id[1] - 0x40) << 21;
    v |= (u32)(id[2] - 0x40) << 16;
    int hex = 0;
    for (int i = 3; i < 7; i++) {
        char c = id[i];
        int d = c >= '0' && c <= '9' ? c - '0'
                : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
        hex = (hex << 4) | d;
    }
    v |= (u32)(hex & 0xff) << 8;
    v |= (u32)((hex >> 8) & 0xff);
    return v;
}
/* Find a device by _HID; returns device path in out, 1 if found. */
static int aml_find_device(const char *hid, char *out, int cap)
{
    aml_init();
    u32 want = aml_eisaid(hid);
    for (int i = 0; i < g_aml_obj_count; i++) {
        const char *path = g_aml_objs[i].path;
        int len = slen(path);
        if (len < 4 || !seq(path + len - 4, "_HID"))
            continue;
        aml_value v;
        if (!aml_eval_path(path, NULL, 0, &v))
            continue;
        int match = 0;
        if (v.type == 2 && seq(v.s, hid))
            match = 1;
        if (v.type == 1 && (u32)v.i == want)
            match = 1;
        if (!match)
            continue;
        copy_bounded(out, cap, path);
        out[slen(out) - 5] = 0;         /* strip ._HID */
        return 1;
    }
    return 0;
}
/* Call _REG(space, 1) for every scope holding an EC region, once. */
static void aml_ec_reg(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    aml_init();
    for (int i = 0; i < g_aml_obj_count; i++) {
        if (g_aml_objs[i].type != AML_OBJ_REGION ||
            g_aml_objs[i].space != 3)
            continue;
        char scope[AML_PATH_LEN];
        copy_bounded(scope, sizeof(scope), g_aml_objs[i].path);
        int len = slen(scope);
        while (len > 0 && scope[len - 1] != '.')
            len--;
        scope[len > 0 ? len - 1 : 0] = 0;
        /* _REG may live in the region scope or a parent. */
        for (;;) {
            char reg[AML_PATH_LEN];
            aml_join_path(reg, sizeof(reg), scope, "_REG");
            if (aml_find_obj(reg) >= 0) {
                u64 args[2] = {3, 1};
                aml_value out;
                aml_eval_path(reg, args, 2, &out);
                break;
            }
            int l = slen(scope);
            if (l == 0)
                break;
            while (l > 0 && scope[l - 1] != '.')
                l--;
            scope[l > 0 ? l - 1 : 0] = 0;
        }
    }
}

/* --- battery / AC / backlight via AML ------------------------------------ */
static int g_battery_percent = -1;      /* -1 unknown */
static int g_battery_state;             /* _BST bits: 1 dischg 2 chg 4 crit */
static int g_battery_rate;              /* mW or mA, as reported */
static int g_battery_remaining = -1;    /* -1 unknown (not empty) */
static int g_battery_full;
static int g_battery_voltage;
static int g_ac_online = -1;
static char g_battery_path[AML_PATH_LEN];
static char g_ac_path[AML_PATH_LEN];
static char g_backlight_path[AML_PATH_LEN];
static u64 g_battery_last_poll;
static int g_battery_aml_tried;
/* Diagnostics for the "?" percent: which stage failed, raw values,
 * and the AML error snapshot taken right after each eval (later
 * evals like _PSR used to overwrite g_aml_error, hiding the cause).
 * stage: 0 not-polled 1 no-device 2 bst-missing 3 bst-not-pkg
 * 4 bst-short 5 remaining-unknown 6 full-unknown 7 ok */
static int g_batt_diag_stage;
static int g_batt_diag_sta = -1;        /* _STA value, -1 unknown */
static int g_batt_diag_bst_type = -1;   /* aml_value type, -1 missing */
static int g_batt_diag_bst_len = -1;
static int g_batt_diag_bst_err;
static int g_batt_diag_full_err;
static int g_batt_diag_full_src;        /* 0 none 1 _BFC 2 _BIF 3 _BIX */
static u64 g_batt_diag_raw_rem;
static u64 g_batt_diag_raw_full;
static const char *battery_diag_stage_name(int stage)
{
    switch (stage) {
    case 1: return "no-device";
    case 2: return "bst-missing";
    case 3: return "bst-not-pkg";
    case 4: return "bst-short";
    case 5: return "remaining-unknown";
    case 6: return "full-unknown";
    case 7: return "ok";
    default: return "not-polled";
    }
}
/* Pure stage classification (host-tested). remaining/full are the
 * raw u64 values; 0xffffffff is the ACPI "unknown" sentinel and
 * anything above INT_MAX cannot be stored in the int fields. */
static int battery_diag_classify(int bst_found, int bst_type,
                                 int bst_len, u64 remaining, u64 full)
{
    if (!bst_found)
        return 2;
    if (bst_type != 4)
        return 3;
    if (bst_len < 4)
        return 4;
    if (remaining == 0xffffffffULL || remaining > 0x7fffffffULL)
        return 5;
    if (full == 0 || full == 0xffffffffULL || full > 0x7fffffffULL)
        return 6;
    return 7;
}

/* Percent from remaining/full capacity; -1 when either is unknown
 * (remaining < 0 or full <= 0) so an unknown _BST never reads as 0%.
 * 64-bit math: capacities can be near 2^31. */
static int battery_percent_calc(int remaining, int full)
{
    if (remaining < 0 || full <= 0)
        return -1;
    long long pct = (long long)remaining * 100 / full;
    if (pct > 100)
        pct = 100;
    return (int)pct;
}
static int aml_pkg_int(aml_value *pkg, int index, u64 *out)
{
    if (pkg->type != 4 || index >= pkg->pkg_len)
        return 0;
    *out = aml_to_int(&pkg->pkg[index]);
    return 1;
}
static void aml_run_ini(void);
static void battery_poll(int force)
{
    battery_detect();
    if (g_battery_present != 1)
        return;
    u64 now = read_tsc();
    if (!force && g_battery_last_poll && g_tsc_per_ms &&
        now - g_battery_last_poll < g_tsc_per_ms * 20000)
        return;
    g_battery_last_poll = now;
    aml_init();
    if (!g_battery_path[0]) {
        if (!aml_find_device("PNP0C0A", g_battery_path,
                             sizeof(g_battery_path))) {
            g_battery_aml_tried = 1;
            g_batt_diag_stage = 1;
            return;
        }
        aml_ec_reg();
    }
    aml_run_ini();
    char path[AML_PATH_LEN];
    aml_value v;
    /* _STA is diagnostic only (some firmware report odd values);
     * never gate _BST on it. */
    g_batt_diag_sta = -1;
    aml_join_path(path, sizeof(path), g_battery_path, "_STA");
    g_aml_error = 0;
    if (aml_eval_path(path, NULL, 0, &v) && v.type == 1)
        g_batt_diag_sta = (int)v.i;
    u64 state = 0, rate = 0, remaining = 0xffffffffULL, voltage = 0;
    aml_join_path(path, sizeof(path), g_battery_path, "_BST");
    int bst_found = aml_find_obj(path) >= 0;
    g_batt_diag_bst_type = -1;
    g_batt_diag_bst_len = -1;
    g_batt_diag_bst_err = 0;
    g_aml_error = 0;
    g_aml_error_path[0] = 0;
    if (bst_found && aml_eval_path(path, NULL, 0, &v)) {
        g_batt_diag_bst_type = v.type;
        g_batt_diag_bst_len = v.type == 4 ? v.pkg_len : -1;
        if (v.type == 4) {
            aml_pkg_int(&v, 0, &state);
            aml_pkg_int(&v, 1, &rate);
            aml_pkg_int(&v, 2, &remaining);
            aml_pkg_int(&v, 3, &voltage);
            g_battery_state = (int)state;
            g_battery_rate = rate == 0xffffffffULL ? 0 : (int)rate;
            g_battery_voltage = voltage == 0xffffffffULL ? 0
                                                          : (int)voltage;
            if (remaining != 0xffffffffULL &&
                remaining <= 0x7fffffffULL)
                g_battery_remaining = (int)remaining;
        }
    }
    g_batt_diag_bst_err = g_aml_error;
    g_batt_diag_raw_rem = remaining;
    u64 full = 0;
    g_batt_diag_full_src = 0;
    g_batt_diag_full_err = 0;
    aml_join_path(path, sizeof(path), g_battery_path, "_BFC");
    g_aml_error = 0;
    if (aml_eval_path(path, NULL, 0, &v) && v.type == 1 && v.i &&
        v.i != 0xffffffffULL) {
        full = v.i;
        g_batt_diag_full_src = 1;
    }
    if (!full)
        g_batt_diag_full_err = g_aml_error;
    if (!full) {
        /* _BIF: [unit, design, last-full, ...] index 2.
         * _BIX: [rev, unit, design, last-full, ...] index 3;
         * newer firmware may only provide _BIX. */
        aml_join_path(path, sizeof(path), g_battery_path, "_BIF");
        g_aml_error = 0;
        if (aml_eval_path(path, NULL, 0, &v) && v.type == 4 &&
            aml_pkg_int(&v, 2, &full) && full &&
            full != 0xffffffffULL)
            g_batt_diag_full_src = 2;
        else {
            full = 0;
            if (g_aml_error)
                g_batt_diag_full_err = g_aml_error;
            aml_join_path(path, sizeof(path), g_battery_path, "_BIX");
            g_aml_error = 0;
            if (aml_eval_path(path, NULL, 0, &v) && v.type == 4 &&
                aml_pkg_int(&v, 3, &full) && full &&
                full != 0xffffffffULL)
                g_batt_diag_full_src = 3;
            else {
                full = 0;
                if (g_aml_error)
                    g_batt_diag_full_err = g_aml_error;
            }
        }
    }
    g_batt_diag_raw_full = full;
    if (full && full <= 0x7fffffffULL)
        g_battery_full = (int)full;
    g_batt_diag_stage = battery_diag_classify(
        bst_found, g_batt_diag_bst_type, g_batt_diag_bst_len,
        remaining, full);
    if (g_battery_full > 0)
        g_battery_percent = battery_percent_calc(g_battery_remaining,
                                                 g_battery_full);
    if (!g_ac_path[0])
        aml_find_device("PNP0C09", g_ac_path, sizeof(g_ac_path));
    if (g_ac_path[0]) {
        aml_join_path(path, sizeof(path), g_ac_path, "_PSR");
        if (aml_eval_path(path, NULL, 0, &v) && v.type == 1)
            g_ac_online = v.i ? 1 : 0;
    }
}
/* Run every _INI once, like a real OS: EC and battery devices often
 * stay inert until their _INI (or a parent's) has executed. Failures
 * are ignored per-method. */
static void aml_run_ini(void)
{
    if (g_aml_ini_done)
        return;
    g_aml_ini_done = 1;
    aml_init();
    aml_ec_reg();
    int ran = 0;
    for (int i = 0; i < g_aml_obj_count && ran < 256; i++) {
        const char *path = g_aml_objs[i].path;
        int len = slen(path);
        if (g_aml_objs[i].type != AML_OBJ_METHOD || len < 4 ||
            !seq(path + len - 4, "_INI"))
            continue;
        aml_value v;
        aml_eval_path(path, NULL, 0, &v);
        ran++;
    }
    g_aml_error = 0;
    g_aml_error_path[0] = 0;
}
/* Backlight via _BCL/_BCM/_BQC. Returns 1 if a _BCM exists. */
static int backlight_available(void)
{
    aml_init();
    if (g_backlight_path[0])
        return 1;
    for (int i = 0; i < g_aml_obj_count; i++) {
        const char *path = g_aml_objs[i].path;
        int len = slen(path);
        if (len >= 4 && seq(path + len - 4, "_BCM") &&
            g_aml_objs[i].type == AML_OBJ_METHOD) {
            copy_bounded(g_backlight_path, sizeof(g_backlight_path), path);
            g_backlight_path[slen(g_backlight_path) - 5] = 0;
            aml_ec_reg();
            return 1;
        }
    }
    return 0;
}
static void backlight_apply(int percent)
{
    if (!backlight_available())
        return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    g_brightness = percent;
    char path[AML_PATH_LEN];
    aml_value v;
    int level = percent;                /* fallback: direct percent */
    aml_join_path(path, sizeof(path), g_backlight_path, "_BCL");
    if (aml_eval_path(path, NULL, 0, &v) && v.type == 4 &&
        v.pkg_len > 2) {
        /* _BCL: [AC level, battery level, supported levels...] */
        int best = -1, best_diff = 100000;
        for (int i = 2; i < v.pkg_len; i++) {
            int lv = (int)aml_to_int(&v.pkg[i]);
            int diff = lv - percent;
            if (diff < 0) diff = -diff;
            if (diff < best_diff) {
                best_diff = diff;
                best = lv;
            }
        }
        if (best >= 0)
            level = best;
    }
    aml_join_path(path, sizeof(path), g_backlight_path, "_BCM");
    u64 arg = (u64)level;
    aml_eval_path(path, &arg, 1, &v);
}
