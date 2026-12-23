/* Lookbehinds, which ECMAScript matches from right to left. The engine only looks back
 * over a limited length and always matches forwards, which gives other captures. Here
 * each part steps back by its own length and has the rest of the way to the left
 * nested inside:
 *
 *   ab       (?<=(?=b)(?=(?<=a)).)
 *   x+       a routine that steps over one x and calls itself, or goes on
 *   (...)    a mark at the right end; at the left end a routine reads up to the mark
 *
 * Routines stand in one (?(DEFINE)...) before the assertion. A call returns all
 * captures of the lookbehind. The comment before it holds the lookbehind as written,
 * for a runner over a matcher that has the real thing. Included by regexp_pattern.h. */

enum {
  RX_BEHIND_NESTING = 16, /* Steps inside each other before a routine starts. */
  RX_BEHIND_RUN = 100,    /* Characters that one step takes. */
  RX_BEHIND_ROUNDS = 1000,
  RX_BEHIND_SIZE = 1 << 20
};

typedef struct {
  uint16_t *unit;
  size_t count, capacity;
} RxText;

typedef enum {
  RX_CHARACTER, /* One character. */
  RX_TEXT,      /* Text of a limited length, or none at all. */
  RX_SEQUENCE,
  RX_CHOICE,
  RX_CAPTURE,
  RX_LOOP_OF,
  RX_AHEAD, /* A routine. */
  RX_BEHIND,
  RX_BACK /* A reference. */
} RxKind;

typedef struct RxNode {
  RxKind kind;
  struct RxNode *child, *last, *next, *all;
  size_t text, length; /* In the pool. */
  uint32_t group;      /* RX_CAPTURE: the first of five; RX_AHEAD: the routine. */
  uint32_t low, high, reference[8];
  int lazy, negative, captures;
  int nothing; /* RX_TEXT: no character. */
} RxNode;

/* What is left to do on the way to the left. LEVEL counts the loops around it. */
typedef struct RxRest {
  enum {
    RX_DO_NODE,
    RX_DO_CAPTURE,
    RX_DO_ROUND, /* A round of the innermost loop ends. */
    RX_DO_LOOP,  /* NODE again and again, then NEXT. */
    RX_DO_SHARED /* NEXT, from more than one place. */
  } what;

  int level;
  const RxNode *node;
  uint32_t group;
  const struct RxRest *next;
  struct RxRest *all;
} RxRest;

/* A round of a loop that matches nothing does not count. STATE is the innermost loop
 * whose round has matched something, or 0. Each routine is for one state. */
typedef struct RxRoutine {
  enum { RX_REST, RX_REPEAT, RX_FIND, RX_MARK } what;

  int state;
  const RxNode *node;
  const RxRest *rest;
  uint32_t number, mark;
  struct RxRoutine *next;
} RxRoutine;

typedef struct {
  RxText pool, define; /* The texts of nodes; the first routines. */
  RxNode *nodes;
  RxRest *rests;
  RxRoutine *routine, **last;
  uint32_t *kept; /* The captures that a call returns. */
  size_t kept_count, kept_capacity;
  unsigned mode;
  int nesting;
} RxBehind;

/* Moves what was written from START on to TEXT. */
static void rx_cut(Rx *rx, size_t start, RxText *text) {
  for (size_t i = start; i < rx->count && !rx->error; i++) {
    text->unit =
        rx_grow(rx, text->unit, text->count, &text->capacity, sizeof *text->unit);
    if (text->count < text->capacity) {
      text->unit[text->count++] = rx->out[i];
    }
  }
  rx->count = start;
}

static void rx_paste(Rx *rx, const uint16_t *unit, size_t count) {
  for (size_t i = 0; i < count; i++) {
    rx_unit(rx, unit[i]);
  }
}

static uint32_t rx_helper(Rx *rx, uint32_t outer) {
  rx->outer = outer;
  rx_open_group(rx);
  rx->outer = 0;
  return (uint32_t)rx->engine;
}

static RxNode *rx_node(Rx *rx, RxBehind *b, RxKind kind) {
  RxNode *node = calloc(1, sizeof *node);
  if (!node) {
    rx_fail(rx, "out of memory");
    return NULL;
  }
  node->kind = kind;
  node->all = b->nodes;
  b->nodes = node;
  return node;
}

static void rx_append(RxNode *parent, RxNode *child) {
  if (parent && child) {
    *(parent->last ? &parent->last->next : &parent->child) = child;
    parent->last = child;
    parent->captures |= child->captures;
  }
}

static const RxRest *rx_rest(Rx *rx, RxBehind *b, int what, int level,
                             const RxNode *node, uint32_t group, const RxRest *next) {
  RxRest *rest = malloc(sizeof *rest);
  if (!rest) {
    rx_fail(rx, "out of memory");
    return next;
  }
  *rest = (RxRest){what, level, node, group, next, b->rests};
  b->rests = rest;
  return rest;
}

/* A routine to be written later. The same one serves the same purpose twice. */
static uint32_t rx_routine(Rx *rx, RxBehind *b, int what, int state, const RxNode *node,
                           const RxRest *rest, uint32_t mark) {
  for (RxRoutine *r = b->routine; r && what != RX_MARK; r = r->next) {
    if ((int)r->what == what && r->state == state && r->node == node &&
        r->rest == rest) {
      return r->number;
    }
  }
  RxRoutine *routine = malloc(sizeof *routine);
  if (!routine) {
    rx_fail(rx, "out of memory");
    return 0;
  }
  *routine = (RxRoutine){what, state, node, rest, rx_helper(rx, 0), mark, NULL};
  if (what == RX_MARK) {
    for (int i = 0; i < 3; i++) {
      rx_helper(rx, 0);
    }
  }
  *b->last = routine;
  b->last = &routine->next;
  return routine->number;
}

/* ---- Reading ---- */

static RxNode *rx_behind_choice(Rx *rx, RxBehind *b, uint32_t outer);

/* Goes on where the empty groups ONE and OTHER ended at the same place. */
static void rx_behind_equal(Rx *rx, uint32_t one, uint32_t other) {
  for (int i = 0; i < 2; i++) {
    rx_emit(rx, "(?C'G");
    rx_number(rx, i ? other : one, 10);
    rx_unit(rx, ',');
    rx_number(rx, i ? one : other, 10);
    rx_emit(rx, "')");
  }
}

static void rx_capture_begin(Rx *rx, RxBehind *b, RxNode *node, uint32_t outer) {
  size_t start = rx->count;
  uint32_t group = node->group = rx_helper(rx, 0);
  rx_helper(rx, outer);
  for (int i = 0; i < 3; i++) {
    rx_helper(rx, 0);
  }
  rx_emit(rx, "((");
  rx_any(rx);
  rx_emit(rx, "*?()");
  rx_behind_equal(rx, group + 2, group + 4);
  rx_emit(rx, "))(())");
  rx_cut(rx, start, &b->define);
  b->kept = rx_grow(rx, b->kept, b->kept_count, &b->kept_capacity, sizeof *b->kept);
  if (b->kept_count < b->kept_capacity) {
    b->kept[b->kept_count++] = group + 1;
  }
  node->captures = 1;
}

/* Keeps what was written from START on as the text of NODE. */
static void rx_keep(Rx *rx, RxBehind *b, RxNode *node, size_t start) {
  unsigned changed = (rx->mode ^ b->mode) & RX_IGNORE;
  RxText text = {0};
  rx_cut(rx, start, &text);
  if (changed) {
    rx_folding(rx);
  }
  rx_paste(rx, text.unit, text.count);
  if (changed) {
    rx_unit(rx, ')');
  }
  free(text.unit);
  if (node) {
    node->text = b->pool.count;
    rx_cut(rx, start, &b->pool);
    node->length = b->pool.count - node->text;
  }
  rx->count = start;
}

/* The groups that the reference at the current place names, by program number. */
static RxNode *rx_behind_reference(Rx *rx, RxBehind *b) {
  RxNode *node = rx_node(rx, b, RX_BACK);
  size_t count = 0;
  if (rx_take(rx, 'k')) {
    RxName name = {0};
    if (rx_take(rx, '<') && rx_group_name(rx, &name.start, &name.length)) {
      for (size_t i = 0; node && i < rx->name_count && count < 7; i++) {
        if (rx_same_name(rx, &rx->name[i], name.start, name.length)) {
          node->reference[count++] = rx->name[i].group;
        }
      }
      rx->names_count = name.start;
    }
  } else {
    while (node && rx_digit(rx_peek(rx, 0))) {
      node->reference[0] = node->reference[0] * 10 + rx->text[rx->at++] - '0';
    }
  }
  if (node) {
    rx_keep(rx, b, node, rx->count);
  }
  return node;
}

/* Whether the escape at the current place, after its backslash, is a reference. */
static int rx_refers(const Rx *rx) {
  unsigned c = rx_peek(rx, 0);
  if (c == 'k') {
    return rx_points(rx) || rx->named;
  }
  uint32_t number = 0;
  for (size_t i = 0; rx_digit(c); c = rx_peek(rx, ++i)) {
    number = number > 1000000 ? number : number * 10 + c - '0';
    if (!number) {
      return 0;
    }
  }
  return number && number <= rx->total;
}

static RxNode *rx_behind_group(Rx *rx, RxBehind *b, uint32_t outer) {
  unsigned mode = rx->mode;
  RxNode *node = NULL;
  size_t open = rx->open_count, start = rx->count;
  RxHead head = rx_head(rx);
  if (head.assertion == RX_LOOKS_AHEAD) {
    if ((node = rx_node(rx, b, RX_AHEAD))) {
      node->group = rx_helper(rx, 0);
      size_t first = rx->engine;
      int behind = rx->behind;
      rx->behind = 0;
      rx_disjunction(rx);
      rx->behind = behind;
      rx_keep(rx, b, node, start);
      rx_unit(rx, '(');
      rx_paste(rx, b->pool.unit + node->text, node->length);
      rx_unit(rx, ')');
      rx_cut(rx, start, &b->define);
      for (size_t i = first + 1; !head.negative && i <= rx->engine; i++) {
        b->kept =
            rx_grow(rx, b->kept, b->kept_count, &b->kept_capacity, sizeof *b->kept);
        if (b->kept_count < b->kept_capacity) {
          b->kept[b->kept_count++] = (uint32_t)i;
        }
        node->captures = 1;
      }
    }
  } else if (head.assertion) {
    node = rx_node(rx, b, RX_BEHIND);
    rx_append(node, rx_behind_choice(rx, b, 0));
  } else if (head.group || (rx->repeated[open] & RX_HOLDS)) {
    if ((node = rx_node(rx, b, RX_CAPTURE))) {
      rx_capture_begin(rx, b, node, outer);
      if (head.group) {
        rx->group[head.group] = node->group + 1;
      }
      rx_append(node, rx_behind_choice(rx, b, node->group + 1));
    }
  } else {
    node = rx_behind_choice(rx, b, outer);
  }
  if (node && head.assertion) {
    node->negative = head.negative;
  }
  if (head.group) {
    rx->closed[head.group] = 1;
  }
  rx_take(rx, ')');
  rx->mode = mode;
  return node;
}

static RxNode *rx_behind_loop(Rx *rx, RxBehind *b, RxNode *child) {
  uint32_t low = 0, high = UINT32_MAX;
  if (rx_take(rx, '+')) {
    low = 1;
  } else if (rx_take(rx, '?')) {
    high = 1;
  } else if (!rx_take(rx, '*') && !(rx_is(rx, 0, '{') && rx_braces(rx, &low, &high))) {
    return child;
  }
  RxNode *node = rx_node(rx, b, RX_LOOP_OF);
  if (node) {
    node->lazy = rx_take(rx, '?');
    node->low = low;
    node->high = high;
    rx_append(node, child);
  }
  return node;
}

static RxNode *rx_behind_atom(Rx *rx, RxBehind *b, uint32_t outer) {
  size_t start = rx->count;
  unsigned c = rx_peek(rx, 0);
  if (rx_take(rx, '(')) {
    return rx_behind_group(rx, b, outer);
  }
  RxNode *node;
  if (rx_take(rx, '\\') && rx_refers(rx)) {
    return rx_behind_reference(rx, b);
  }
  node = rx_node(rx, b, RX_CHARACTER);
  if (!node) {
    return NULL;
  }
  if (c == '\\') {
    node->nothing = !rx_escape(rx);
  } else if (rx_take(rx, '[')) {
    int strings = 0;
    rx_class_atom(rx, &strings);
    node->kind = strings ? RX_TEXT : RX_CHARACTER;
  } else {
    node->nothing = !rx_plain_atom(rx, c);
  }
  if (node->nothing) {
    node->kind = RX_TEXT;
  }
  rx_keep(rx, b, node, start);
  return node;
}

static RxNode *rx_behind_choice(Rx *rx, RxBehind *b, uint32_t outer) {
  RxNode *choice = rx_node(rx, b, RX_CHOICE);
  if (++rx->depth > RX_MAX_DEPTH) {
    rx_fail(rx, "pattern nested too deeply");
  }
  do {
    RxNode *sequence = rx_node(rx, b, RX_SEQUENCE);
    while (sequence && rx_more(rx) && !rx_is(rx, 0, '|') && !rx_is(rx, 0, ')')) {
      RxNode *part = rx_behind_loop(rx, b, rx_behind_atom(rx, b, outer));
      rx_append(sequence, part);
    }
    rx_append(choice, sequence);
  } while (rx_take(rx, '|'));
  rx->depth--;
  return choice;
}

/* ---- Writing it as it was ---- */

static void rx_behind_written(Rx *rx, const RxBehind *b, const RxNode *node) {
  if (!node) {
    return;
  }
  switch (node->kind) {
  case RX_CHARACTER:
  case RX_TEXT:
    rx_paste(rx, b->pool.unit + node->text, node->length);
    break;
  case RX_SEQUENCE:
    for (const RxNode *n = node->child; n; n = n->next) {
      rx_behind_written(rx, b, n);
    }
    break;
  case RX_LOOP_OF:
  case RX_CHOICE:
    rx_emit(rx, "(?:");
    for (const RxNode *n = node->child; n; n = n->next) {
      rx_behind_written(rx, b, n);
      if (n->next) {
        rx_unit(rx, '|');
      }
    }
    rx_unit(rx, ')');
    if (node->kind == RX_LOOP_OF) {
      rx_unit(rx, '{');
      rx_number(rx, node->low, 10);
      rx_unit(rx, ',');
      if (node->high <= RX_MAX_REPEAT) {
        rx_number(rx, node->high, 10);
      }
      rx_emit(rx, node->lazy ? "}?" : "}");
    }
    break;
  case RX_CAPTURE:
    rx_emit(rx, "()(");
    rx_behind_written(rx, b, node->child);
    rx_emit(rx, ")()()()");
    break;
  case RX_AHEAD:
    rx_emit(rx, node->negative ? "()(?!" : "()(?=");
    rx_paste(rx, b->pool.unit + node->text, node->length);
    rx_unit(rx, ')');
    break;
  case RX_BEHIND:
    rx_emit(rx, node->negative ? "(?<!" : "(?<=");
    rx_behind_written(rx, b, node->child);
    rx_unit(rx, ')');
    break;
  case RX_BACK:
    for (int i = 0; node->reference[i]; i++) {
      uint32_t group = rx->group[node->reference[i]];
      if (rx->closed[node->reference[i]] && group) {
        rx_emit(rx, "(?(");
        rx_number(rx, group, 10);
        rx_emit(rx, ")\\");
        rx_number(rx, group, 10);
        rx_unit(rx, ')');
      }
    }
    break;
  }
}

/* ---- Writing it from right to left ---- */

static void rx_behind_run(Rx *rx, RxBehind *b, const RxRest *rest, int state);

static void rx_behind_call(Rx *rx, const RxBehind *b, uint32_t routine) {
  rx_emit(rx, "(?");
  rx_number(rx, routine, 10);
  for (size_t i = 0; i < b->kept_count; i++) {
    rx_unit(rx, i ? ',' : '(');
    rx_number(rx, b->kept[i], 10);
  }
  rx_emit(rx, b->kept_count ? "))" : ")");
}

/* Calls the routine before GROUP, which sets it. */
static void rx_behind_set(Rx *rx, uint32_t group) {
  rx_emit(rx, "(?");
  rx_number(rx, group - 1, 10);
  rx_unit(rx, '(');
  rx_number(rx, group, 10);
  rx_emit(rx, "))");
}

/* Goes on only where the text of the group fits up to the mark. */
static void rx_behind_fits(Rx *rx, const RxBehind *b, const RxNode *node,
                           uint32_t mark) {
  int folding = node->length != 0;
  rx_emit(rx, "(?=");
  if (folding) {
    rx_paste(rx, b->pool.unit + node->text, node->length - 1);
  }
  rx_unit(rx, '\\');
  rx_number(rx, node->group, 10);
  rx_emit(rx, folding ? ")(?" : "(?");
  rx_number(rx, mark + 2, 10);
  rx_emit(rx, "))");
}

/* REST for more than one place. */
static const RxRest *rx_behind_shared(Rx *rx, RxBehind *b, const RxRest *rest) {
  if (!rest || rest->what == RX_DO_SHARED || rest->what == RX_DO_LOOP) {
    return rest;
  }
  return rx_rest(rx, b, RX_DO_SHARED, rest->level, NULL, 0, rest);
}

/* One step to the left over the COUNT characters that TEXT matches. */
static void rx_behind_step(Rx *rx, RxBehind *b, const RxText *text, uint32_t count,
                           const RxRest *rest, int state) {
  rx_emit(rx, "(?<=");
  if (rest) {
    rx_emit(rx, "(?=");
  }
  rx_paste(rx, text->unit, text->count);
  if (rest) {
    rx_emit(rx, ")(?=");
    rx_behind_run(rx, b, rest, state);
    rx_unit(rx, ')');
    rx_any(rx);
    if (count > 1) {
      rx_unit(rx, '{');
      rx_number(rx, count, 10);
      rx_unit(rx, '}');
    }
  }
  rx_unit(rx, ')');
}

/* Characters in a row, the last of which is REST's first node. */
static void rx_behind_characters(Rx *rx, RxBehind *b, const RxRest *rest) {
  const RxNode *run[RX_BEHIND_RUN];
  uint32_t count = 0;
  int level = rest->level;
  RxText text = {0};
  size_t start = rx->count;
  while (rest && rest->what == RX_DO_NODE && rest->node->kind == RX_CHARACTER &&
         rest->level == level && count < RX_BEHIND_RUN) {
    run[count++] = rest->node;
    rest = rest->next;
  }
  for (uint32_t i = count; i--;) {
    rx_paste(rx, b->pool.unit + run[i]->text, run[i]->length);
  }
  rx_cut(rx, start, &text);
  rx_behind_step(rx, b, &text, count, rest, level);
  free(text.unit);
}

/* At most REST->group rounds of its node, then the rest. */
static void rx_behind_rounds(Rx *rx, RxBehind *b, const RxRest *rest, int state) {
  const RxNode *node = rest->node;
  int level = rest->level + 1;
  const RxRest *again = rest, *after = rest->next;
  if (rest->group) { /* A limited number. */
    after = rx_behind_shared(rx, b, after);
    again = rest->group == 1
                ? after
                : rx_rest(rx, b, RX_DO_LOOP, rest->level, node, rest->group - 1, after);
  }
  again = rx_rest(rx, b, RX_DO_ROUND, level, NULL, 0, again);
  again = rx_rest(rx, b, RX_DO_NODE, level, node->child, 0, again);
  rx_emit(rx, "(?:");
  rx_behind_run(rx, b, node->lazy ? after : again, state);
  rx_unit(rx, '|');
  rx_behind_run(rx, b, node->lazy ? again : after, state);
  rx_unit(rx, ')');
}

static void rx_behind_loops(Rx *rx, RxBehind *b, const RxNode *node, const RxRest *rest,
                            int level, int state) {
  /* What comes before a loop does not matter when nothing does. */
  uint32_t more = !rest && !node->captures ? 0 : node->high - node->low;
  int endless = more && node->high > RX_MAX_REPEAT;
  if (node->low > RX_BEHIND_ROUNDS || (!endless && more > RX_BEHIND_ROUNDS)) {
    rx_fail(rx, "lookbehind is too large");
    return;
  }
  if (more) {
    rest = rx_rest(rx, b, RX_DO_LOOP, level, node, endless ? 0 : more, rest);
  }
  for (uint32_t i = 0; i < node->low; i++) {
    rest = rx_rest(rx, b, RX_DO_NODE, level, node->child, 0, rest);
  }
  rx_behind_run(rx, b, rest, state);
}

/* The text of the first of the groups of NODE from I on that is set. */
static void rx_behind_back(Rx *rx, RxBehind *b, const RxNode *node, int i,
                           const RxRest *rest, int level, int state) {
  uint32_t group = 0;
  for (; node->reference[i] && !group; i++) {
    group = rx->closed[node->reference[i]] ? rx->group[node->reference[i]] : 0;
  }
  if (!group) {
    rx_behind_run(rx, b, rest, state);
    return;
  }
  RxNode *one = rx_node(rx, b, RX_BACK);
  if (!one) {
    return;
  }
  uint32_t mark = rx_routine(rx, b, RX_MARK, 0, NULL, NULL, 0);
  one->group = group;
  one->text = node->text;
  one->length = node->length;
  rx_emit(rx, "(?(");
  rx_number(rx, group, 10);
  rx_unit(rx, ')');
  rx_behind_set(rx, mark + 1);
  rx_emit(rx, "(?:");
  rx_behind_fits(rx, b, one, mark);
  rx_behind_run(rx, b, rest, state);
  rx_unit(rx, '|');
  uint32_t find = rx_routine(rx, b, RX_FIND, level, one, rest, mark);
  rx_emit(rx, "(?<=(?=");
  rx_behind_call(rx, b, find);
  rx_unit(rx, ')');
  rx_any(rx);
  rx_emit(rx, "))|");
  rx_behind_back(rx, b, node, i, rest, level, state);
  rx_unit(rx, ')');
}

/* NODE and then REST, both to the left of the current place. */
static void rx_behind_node(Rx *rx, RxBehind *b, const RxNode *node, const RxRest *rest,
                           int level, int state) {
  switch (node->kind) {
  case RX_CHARACTER:
    break; /* rx_behind_characters. */
  case RX_TEXT:
    rx_emit(rx, "(?<=");
    if (rest) {
      rx_emit(rx, "(?=");
      rx_behind_run(rx, b, rest, node->nothing ? state : level);
      rx_unit(rx, ')');
    }
    rx_paste(rx, b->pool.unit + node->text, node->length);
    rx_unit(rx, ')');
    break;
  case RX_SEQUENCE:
    for (const RxNode *n = node->child; n; n = n->next) {
      rest = rx_rest(rx, b, RX_DO_NODE, level, n, 0, rest);
    }
    rx_behind_run(rx, b, rest, state);
    break;
  case RX_CHOICE:
    if (!node->child->next) {
      rx_behind_node(rx, b, node->child, rest, level, state);
      break;
    }
    rest = rx_behind_shared(rx, b, rest);
    rx_emit(rx, "(?:");
    for (const RxNode *n = node->child; n; n = n->next) {
      rx_behind_node(rx, b, n, rest, level, state);
      if (n->next) {
        rx_unit(rx, '|');
      }
    }
    rx_unit(rx, ')');
    break;
  case RX_CAPTURE:
    rx_behind_set(rx, node->group + 4);
    rest = rx_rest(rx, b, RX_DO_CAPTURE, level, NULL, node->group + 1, rest);
    rx_behind_run(rx, b, rx_rest(rx, b, RX_DO_NODE, level, node->child, 0, rest),
                  state);
    break;
  case RX_LOOP_OF:
    rx_behind_loops(rx, b, node, rest, level, state);
    break;
  case RX_AHEAD:
  case RX_BEHIND:
    rx_emit(rx, node->negative ? "(?!" : "(?=");
    if (node->kind == RX_AHEAD) {
      rx_behind_call(rx, b, node->group);
    } else {
      rx_behind_node(rx, b, node->child, NULL, 0, 0);
    }
    rx_unit(rx, ')');
    rx_behind_run(rx, b, rest, state);
    break;
  case RX_BACK:
    rx_behind_back(rx, b, node, 0, rx_behind_shared(rx, b, rest), level, state);
    break;
  }
}

static void rx_behind_run(Rx *rx, RxBehind *b, const RxRest *rest, int state) {
  if (!rest || rx->error) {
    return;
  }
  if (rx->count > RX_BEHIND_SIZE) {
    rx_fail(rx, "lookbehind is too large");
    return;
  }
  state = state > rest->level ? rest->level : state;
  if (b->nesting == RX_BEHIND_NESTING) {
    rest = rx_behind_shared(rx, b, rest);
  }
  b->nesting++;
  switch (rest->what) {
  case RX_DO_NODE:
    if (rest->node->kind == RX_CHARACTER) {
      rx_behind_characters(rx, b, rest);
    } else {
      rx_behind_node(rx, b, rest->node, rest->next, rest->level, state);
    }
    break;
  case RX_DO_CAPTURE:
    rx_emit(rx, "(?=");
    rx_behind_set(rx, rest->group);
    rx_unit(rx, ')');
    rx_behind_run(rx, b, rest->next, state);
    break;
  case RX_DO_ROUND:
    if (state < rest->level) {
      rx_emit(rx, "(?!)");
    } else {
      rx_behind_run(rx, b, rest->next, state);
    }
    break;
  case RX_DO_LOOP:
    rx_behind_call(rx, b, rx_routine(rx, b, RX_REPEAT, state, NULL, rest, 0));
    break;
  case RX_DO_SHARED:
    rx_behind_call(rx, b, rx_routine(rx, b, RX_REST, state, NULL, rest->next, 0));
    break;
  }
  b->nesting--;
}

static void rx_behind_routine(Rx *rx, RxBehind *b, const RxRoutine *routine) {
  rx_unit(rx, '(');
  switch (routine->what) {
  case RX_REST:
    rx_behind_run(rx, b, routine->rest, routine->state);
    break;
  case RX_REPEAT:
    rx_behind_rounds(rx, b, routine->rest, routine->state);
    break;
  case RX_FIND: /* Goes back until the text fits. */
    rx_behind_fits(rx, b, routine->node, routine->mark);
    rx_behind_run(rx, b, routine->rest, routine->state);
    rx_emit(rx, "|(?<=(?=");
    rx_behind_call(rx, b, routine->number);
    rx_unit(rx, ')');
    rx_any(rx);
    rx_unit(rx, ')');
    break;
  case RX_MARK:
    rx_emit(rx, "())(()");
    rx_behind_equal(rx, routine->number + 3, routine->number + 1);
    break;
  }
  rx_unit(rx, ')');
}

/* Reads the lookbehind after its "(?<=" or "(?<!" up to its ")" and writes it. */
static void rx_behind(Rx *rx, int negative) {
  RxBehind b = {.mode = rx->mode};
  RxText body = {0}, comment = {0};
  uint32_t outer = rx->outer;
  size_t start = rx->count;
  b.last = &b.routine;
  RxNode *node = rx_behind_choice(rx, &b, 0);
  size_t helpers = rx->engine;
  if (node && !rx->error) {
    rx_emit(rx, negative ? "(?!" : "(?=");
    rx_behind_node(rx, &b, node, NULL, 0, 0);
    rx_unit(rx, ')');
    rx_cut(rx, start, &body);
    rx_emit(rx, "(?(DEFINE)");
    rx_paste(rx, b.define.unit, b.define.count);
    for (const RxRoutine *r = b.routine; r && !rx->error; r = r->next) {
      rx_behind_routine(rx, &b, r);
    }
    rx_unit(rx, ')');
    rx_paste(rx, body.unit, body.count);
    body.count = 0;
    rx_cut(rx, start, &body);

    rx_emit(rx, negative ? "(?<!" : "(?<=");
    rx_behind_written(rx, &b, node);
    rx_unit(rx, ')');
    for (; helpers < rx->engine; helpers++) {
      rx_emit(rx, "()");
    }
    rx_cut(rx, start, &comment);
    rx_emit(rx, "(?#b");
    rx_number(rx, (uint32_t)body.count, 10);
    rx_unit(rx, ':');
    for (size_t i = 0; i < comment.count; i++) {
      unsigned c = comment.unit[i];
      if (c == ')' || c == 1) {
        rx_unit(rx, 1);
        c = c == 1 ? 2 : 3;
      }
      rx_unit(rx, c);
    }
    rx_unit(rx, ')');
    rx_paste(rx, body.unit, body.count);
  }
  rx->outer = outer;
  while (b.nodes) {
    RxNode *next = b.nodes->all;
    free(b.nodes);
    b.nodes = next;
  }
  while (b.rests) {
    RxRest *next = b.rests->all;
    free(b.rests);
    b.rests = next;
  }
  while (b.routine) {
    RxRoutine *next = b.routine->next;
    free(b.routine);
    b.routine = next;
  }
  free(b.kept);
  free(b.pool.unit);
  free(b.define.unit);
  free(body.unit);
  free(comment.unit);
}
