function same(actual, expected) {
  if (actual !== expected) {
    throw new Error(`expected ${expected}, got ${actual}`);
  }
}

const match = /(a)(b)(c)(d)(e)(f)(g)(h)(i)/.exec("-abcdefghi+");
match[1] = "tampered";
same(RegExp.$1, "a");
same(RegExp.$9, "i");
same(RegExp.input, "-abcdefghi+");
same(RegExp["$&"], "abcdefghi");
same(RegExp["$+"], "i");
same(RegExp["$`"], "-");
same(RegExp["$'"], "+");
RegExp.$_ = 42;
same(RegExp.input, "42");
same(RegExp.lastMatch, "abcdefghi");
same(/z/.test("a"), false);
same(RegExp.lastParen, "i");
same(/(a)(z)?/.test("-a+"), true);
same(RegExp.lastParen, "");
same(RegExp.$2, "");
same(RegExp.$9, "");
same(RegExp.leftContext, "-");
same(RegExp.rightContext, "+");
"a1a2".match(/a(\d)/g);
same(RegExp.$1, "2");
"a3a4".replace(/a(\d)/g, "x");
same(RegExp.$1, "4");
const it = "a5a6".matchAll(/a(\d)/g);
same(RegExp.$1, "4");
it.next();
same(RegExp.$1, "5");
it.next();
same(RegExp.$1, "6");
"a7!".split(/(7)/);
same(RegExp.$1, "7");
"x😀y".search(/(😀)/u);
same(RegExp.leftContext, "x");
same(RegExp.rightContext, "y");
same(RegExp.$1, "😀");
/(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)/d.exec("abcdefghij");
same(RegExp.lastParen, "j");
same(RegExp.$9, "i");
/foo/.exec("foo");
same(RegExp.lastParen, "");
same(RegExp.$1, "");
