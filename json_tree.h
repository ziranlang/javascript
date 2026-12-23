/* JSON.stringify for plain values: the runner lays the whole value out as tree
 * bytes at once (docs/value-tree.md in zx-spec), and the text is written from those
 * without another call per value. Included by json.c only. */

typedef struct {
  ZxJsonTree bytes; /* the tree read and the text written */
  const char *gap;
  int gap_size, indented, depth;
  uint32_t left[DEPTH];
  unsigned char record[DEPTH], filled[DEPTH];
} TreeText;

static TreeText tree_state;
static unsigned char tree_text_block[ZX_TREE_BLOCK];

/* SIZE bytes of text at T->bytes.at, quoted and escaped. The bytes end with zeros up to
 * the next multiple of four, and four more can always be read. */
static int tree_quote(TreeText *t, uint32_t size) {
  const unsigned char *in = t->bytes.in + t->bytes.at;
  t->bytes.at += (size + 3) & ~3u;
  if (!zx_json_tree_room(&t->bytes, size + 32)) {
    return 0;
  }
  unsigned char *out = t->bytes.out;
  uint32_t used = t->bytes.used, room = t->bytes.room, at = 0;
  out[used++] = '"';
  while (at < size) {
    uint32_t four = *(const uint32_t *)(in + at);
    uint32_t marks = ((four - 0x20202020u) | ((four ^ 0x22222222u) - 0x01010101u) |
                      ((four ^ 0x5c5c5c5cu) - 0x01010101u)) &
                     ~four & 0x80808080u;
    *(uint32_t *)(out + used) = four;
    if (!marks) {
      at += 4;
      used += 4;
      continue;
    }
    uint32_t skip = marks & 0x80 ? 0 : marks & 0x8000 ? 1 : marks & 0x800000 ? 2 : 3;
    at += skip;
    used += skip;
    if (at >= size) {
      break;
    }
    unsigned c = in[at++];
    if (c < 32 || c == '"' || c == '\\') {
      if (room - used < size - at + 32) {
        t->bytes.used = used;
        if (!zx_json_tree_room(&t->bytes, size - at + 256)) {
          return 0;
        }
        out = t->bytes.out;
        room = t->bytes.room;
      }
      used += (uint32_t)put_escape(out + used, c);
    } else {
      out[used++] = (unsigned char)c;
    }
  }
  used -= at > size ? at - size : 0;
  out[used++] = '"';
  t->bytes.used = used;
  return 1;
}

static int tree_line(TreeText *t, int depth) {
  if (!zx_json_tree_room(&t->bytes, (uint32_t)(depth * t->gap_size) + 32)) {
    return 0;
  }
  t->bytes.out[t->bytes.used++] = '\n';
  for (int i = 0; i < depth; i++) {
    memcpy(t->bytes.out + t->bytes.used, t->gap, (size_t)t->gap_size);
    t->bytes.used += (uint32_t)t->gap_size;
  }
  return 1;
}

enum { TREE_FAILED, TREE_DONE, TREE_FRACTION };

/* Writes up to the end or to a number that is not a small integer. Only its caller
 * can turn that into text: this function works on bytes and stays machine code. */
static int tree_document(TreeText *t) {
  uint32_t *left = t->left;
  unsigned char *record = t->record, *filled = t->filled;
  const unsigned char *in = t->bytes.in;
  int depth = t->depth;
  for (;;) {
    while (depth && !left[depth - 1]) {
      depth--;
      if (filled[depth] && t->indented && !tree_line(t, depth)) {
        return TREE_FAILED;
      }
      if (!zx_json_tree_room(&t->bytes, 8)) {
        return TREE_FAILED;
      }
      t->bytes.out[t->bytes.used++] = record[depth] ? '}' : ']';
      if (!depth) {
        return TREE_DONE;
      }
    }
    if (depth) {
      uint32_t name = 0;
      left[depth - 1]--;
      if (record[depth - 1]) {
        name = t->bytes.at;
        t->bytes.at += 4 + (((*(const uint32_t *)(in + name) >> 3) + 3) & ~3u);
        /* A field that is undefined has no member. */
        if (!*(const uint32_t *)(in + t->bytes.at)) {
          t->bytes.at += 4;
          continue;
        }
      }
      if (!zx_json_tree_room(&t->bytes, 8)) {
        return TREE_FAILED;
      }
      if (filled[depth - 1]) {
        t->bytes.out[t->bytes.used++] = ',';
      }
      filled[depth - 1] = 1;
      if (t->indented && !tree_line(t, depth)) {
        return TREE_FAILED;
      }
      if (record[depth - 1]) {
        uint32_t value = t->bytes.at;
        t->bytes.at = name + 4;
        if (!tree_quote(t, *(const uint32_t *)(in + name) >> 3)) {
          return TREE_FAILED;
        }
        t->bytes.at = value;
        t->bytes.out[t->bytes.used++] = ':';
        if (t->indented) {
          t->bytes.out[t->bytes.used++] = ' ';
        }
      }
    }
    if (!zx_json_tree_room(&t->bytes, 64)) {
      return TREE_FAILED;
    }
    uint32_t head = *(const uint32_t *)(in + t->bytes.at), kind = head & 7;
    unsigned char *out = t->bytes.out + t->bytes.used;
    t->bytes.at += 4;
    if (kind == ZX_TREE_TEXT) {
      if (!tree_quote(t, head >> 3)) {
        return TREE_FAILED;
      }
    } else if (kind == ZX_TREE_INTEGER) {
      t->bytes.used += (uint32_t)put_whole(out, (int32_t)head >> 3);
    } else if (kind == ZX_TREE_NUMBER) {
      t->depth = depth;
      return TREE_FRACTION;
    } else if (kind == ZX_TREE_NOTHING) {
      const char *word = head >> 3 == 3 ? "true" : head >> 3 == 2 ? "false" : "null";
      *(uint32_t *)out = *(const uint32_t *)word;
      out[4] = 'e';
      t->bytes.used += head >> 3 == 2 ? 5 : 4;
    } else {
      *out = kind == ZX_TREE_RECORD ? '{' : '[';
      t->bytes.used++;
      left[depth] = head >> 3;
      record[depth] = kind == ZX_TREE_RECORD;
      filled[depth] = 0;
      depth++;
    }
    if (!depth) {
      return TREE_DONE;
    }
  }
}

static int tree_start(TreeText *t, const unsigned char *tree, uint32_t size,
                      const char *gap, int gap_size) {
  t->bytes.in = tree;
  t->bytes.out = tree_text_block;
  t->bytes.at = t->bytes.used = 0;
  t->depth = 0;
  t->bytes.room = ZX_TREE_BLOCK;
  t->gap = gap;
  t->gap_size = gap_size;
  t->indented = gap_size > 0;
  t->bytes.owned = 0;
  return size < 1000 || zx_json_tree_room(&t->bytes, size) ? tree_document(t)
                                                           : TREE_FAILED;
}

/* The number the document stopped at. There is room for it. */
static void tree_fraction(TreeText *t) {
  double value = *(const double *)(t->bytes.in + t->bytes.at);
  t->bytes.at += 8;
  if (!isfinite(value)) {
    memcpy(t->bytes.out + t->bytes.used, "null", 4);
    t->bytes.used += 4;
    return;
  }
  char *text = zxv_utf8(zxv_to_string(zxv_number(value)));
  uint32_t size = (uint32_t)strlen(text);
  memcpy(t->bytes.out + t->bytes.used, text, size);
  t->bytes.used += size;
  free(text);
}

/* The text of VALUE in *TEXT, or 0 to let the caller go value by value: something
 * in it is not plain, or its prototypes have a toJSON(). */
static int tree_stringify(Value value, const char *gap, int gap_size, Value *text) {
  int type = zxv_value_type(value);
  if (type == ZXV_UNDEFINED || type == ZXV_FUNCTION || type == ZXV_USERDATA ||
      zxv_property_has(bare, zx("toJSON"))) {
    return 0;
  }
  unsigned char *bytes = zx_json_tree_block;
  int size = zxv_tree_data(value, bytes, ZX_TREE_BLOCK - 8);
  if (size < 0) {
    return 0;
  }
  if (size > ZX_TREE_BLOCK - 8) {
    bytes = zx_json_tree_large(value, size);
    if (!bytes) {
      return 0;
    }
  }
  int state = tree_start(&tree_state, bytes, (uint32_t)size, gap, gap_size);
  while (state == TREE_FRACTION) {
    tree_fraction(&tree_state);
    state = !tree_state.depth ? TREE_DONE : tree_document(&tree_state);
  }
  if (bytes != zx_json_tree_block) {
    free(bytes);
  }
  if (state == TREE_DONE) {
    *text = zxv_string_from_utf8(tree_state.bytes.out, tree_state.bytes.used);
  }
  if (tree_state.bytes.owned) {
    free(tree_state.bytes.out);
  }
  return state == TREE_DONE;
}
