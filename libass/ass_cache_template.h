#ifdef CREATE_STRUCT_DEFINITIONS
#undef CREATE_STRUCT_DEFINITIONS
#define START(funcname, structname) \
    typedef struct structname {
#define GENERIC(type, member) \
        type member;
#define STRING(member) \
        ASS_StringView member;
#define VECTOR(member) \
        ASS_Vector member;
#define RECT(member) \
        ASS_Rect member;
#define END(typedefnamename) \
    } typedefnamename;

#elif defined(CREATE_COMPARISON_FUNCTIONS)
#undef CREATE_COMPARISON_FUNCTIONS
#define START(funcname, structname) \
    static bool funcname##_compare(void *key1, void *key2) \
    { \
        struct structname *a = key1; \
        struct structname *b = key2; \
        return // conditions follow
#define GENERIC(type, member) \
            a->member == b->member &&
#define STRING(member) \
            ass_string_equal(a->member, b->member) &&
#define VECTOR(member) \
            a->member.x == b->member.x && a->member.y == b->member.y &&
#define RECT(member) \
            a->member.x_min == b->member.x_min && a->member.y_min == b->member.y_min && \
            a->member.x_max == b->member.x_max && a->member.y_max == b->member.y_max &&

#define END(typedefname) \
            true; \
    }

#elif defined(CREATE_HASH_FUNCTIONS)
#undef CREATE_HASH_FUNCTIONS
#define START(funcname, structname) \
    static ass_hashcode funcname##_hash(void *buf, ass_hashcode hval) \
    { \
        struct structname *p = buf; \
        unsigned char packed[sizeof(*p) + 8] = {0}; \
        size_t used = 0;
#define GENERIC(type, member) \
        memcpy(packed + used, &p->member, sizeof(p->member)); \
        used += sizeof(p->member);
#define STRING(member) \
        hval = ass_hash_buf(p->member.str, p->member.len, hval);
#define VECTOR(member) GENERIC(, member.x); GENERIC(, member.y);
#define RECT(member) \
        GENERIC(, member.x_min); GENERIC(, member.y_min); \
        GENERIC(, member.x_max); GENERIC(, member.y_max);
#define END(typedefname) \
        return used ? ass_hash_buf(packed, (used + 7) & ~(size_t) 7, hval) : hval; \
    }

#else
#error missing defines
#endif



START(font, ass_font_desc )
    STRING(family)
    GENERIC(unsigned, bold)
    GENERIC(unsigned, italic)
    GENERIC(int, vertical)  // @font vertical layout
END(ASS_FontDesc)

// describes an outline bitmap
// outline is refed when inserted and unrefed when dropped
START(bitmap, bitmap_hash_key)
    GENERIC(OutlineHashValue *, outline)
    // quantized transform matrix
    VECTOR(offset)
    VECTOR(matrix_x)
    VECTOR(matrix_y)
    VECTOR(matrix_z)
    // clip region
    RECT(clip)
END(BitmapHashKey)

// font is refed when inserted and unrefed when dropped
START(face_size_metrics, face_size_metrics_hash_key)
    GENERIC(double, size)
    GENERIC(ASS_Font *, font)
    GENERIC(int, face_index)
END(FaceSizeMetricsHashKey)

// font is refed when inserted and unrefed when dropped
START(glyph_metrics, glyph_metrics_hash_key)
    GENERIC(double, size)
    GENERIC(ASS_Font *, font)
    GENERIC(int, face_index)
    GENERIC(int, glyph_index)
END(GlyphMetricsHashKey)

// describes an outline glyph
// font is refed when inserted and unrefed when dropped
START(glyph, glyph_hash_key)
    GENERIC(double, size) // font size
    GENERIC(ASS_Font *, font)
    GENERIC(int, face_index)
    GENERIC(int, glyph_index)
    GENERIC(int, bold)
    GENERIC(int, italic)
    GENERIC(unsigned, flags) // glyph decoration flags
END(GlyphHashKey)

// describes an outline drawing
// on call to ass_cache_get(), text is a non-owning view;
// its content is duplicated when inserted; the copy is freed when dropped
START(drawing, drawing_hash_key)
    STRING(text)
END(DrawingHashKey)

// describes an offset outline
// outline is refed when inserted and unrefed when dropped
START(border, border_hash_key)
    GENERIC(OutlineHashValue *, outline)
    // outline is scaled by 2^scale_ord_x|y before stroking
    // to keep stoker error in allowable range
    GENERIC(int, scale_ord_x)
    GENERIC(int, scale_ord_y)
    VECTOR(border)  // border size in STROKER_ACCURACY units
END(BorderHashKey)

// describes post-combining effects
START(filter, filter_desc)
    GENERIC(int, flags)
    GENERIC(int, be)
    GENERIC(int, blur_x)
    GENERIC(int, blur_y)
    VECTOR(shadow)
END(FilterDesc)

// describes glyph bitmap reference
// bm and bm_o are refed when inserted and unrefed when dropped
START(bitmap_ref, bitmap_ref_key)
    GENERIC(Bitmap *, bm)
    GENERIC(Bitmap *, bm_o)
    VECTOR(pos)
    VECTOR(pos_o)
END(BitmapRef)

#undef START
#undef GENERIC
#undef STRING
#undef VECTOR
#undef RECT
#undef END
