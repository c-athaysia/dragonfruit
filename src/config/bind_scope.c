// canvas_bind_on scopes: "canvas", "dragspawn and canvas",
// "(window or desktop) and not dragspawn". Each word is a set of the 8 states
// in CANVAS_BIND_* (where the pointer is, and whether a dragspawn is on), and
// and, or and not are set operations, so a scope is a set too: a bind works in
// the states of its set, and two binds on the same input conflict when their
// sets share a state.
#include "mango/config/parse.h"
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

struct scope_lexer {
	const char *p;
	bool ok;
};

static void skip_space(struct scope_lexer *l) {
	while (isspace((unsigned char)*l->p))
		l->p++;
}

// the next word is w (a keyword or symbol): take it
static bool take(struct scope_lexer *l, const char *w) {
	skip_space(l);
	size_t n = strlen(w);
	if (strncmp(l->p, w, n) != 0)
		return false;
	// a word must end there, a symbol need not
	if (isalpha((unsigned char)w[0]) && isalnum((unsigned char)l->p[n]))
		return false;
	l->p += n;
	return true;
}

static uint8_t scope_or(struct scope_lexer *l);

static uint8_t scope_atom(struct scope_lexer *l) {
	static const struct {
		const char *name;
		uint8_t set;
	} atoms[] = {
		{"everywhere", CANVAS_BIND_EVERYWHERE},
		{"canvas", CANVAS_BIND_CANVAS},
		{"window", CANVAS_BIND_WINDOW},
		{"desktop", CANVAS_BIND_DESKTOP},
		{"dragspawn", CANVAS_BIND_DRAGSPAWN},
	};
	if (take(l, "not") || take(l, "!"))
		return (uint8_t)~scope_atom(l);
	if (take(l, "(")) {
		uint8_t s = scope_or(l);
		if (!take(l, ")"))
			l->ok = false;
		return s;
	}
	for (size_t i = 0; i < sizeof(atoms) / sizeof(atoms[0]); i++)
		if (take(l, atoms[i].name))
			return atoms[i].set;
	l->ok = false;
	return 0;
}

static uint8_t scope_and(struct scope_lexer *l) {
	uint8_t s = scope_atom(l);
	while (l->ok && (take(l, "and") || take(l, "&&") || take(l, "&")))
		s &= scope_atom(l);
	return s;
}

static uint8_t scope_or(struct scope_lexer *l) {
	uint8_t s = scope_and(l);
	while (l->ok && (take(l, "or") || take(l, "||") || take(l, "|")))
		s |= scope_and(l);
	return s;
}

bool canvas_scope_parse(const char *text, uint8_t *out) {
	struct scope_lexer l = {text ? text : "", true};
	uint8_t s = scope_or(&l);
	skip_space(&l);
	if (!l.ok || *l.p || !s)
		return false;
	*out = s;
	return true;
}
