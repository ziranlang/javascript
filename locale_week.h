/* CLDR 48 week data (LICENSE.unicode). Monday is 1 and Sunday is 7. */
static int week_region(Value region, const char *group) {
  return zx_truth(zx_method(zx(group), "includes", zx_join(" ", region, " ")));
}

static void region_week(Value r, int *first, int *minimal, Value *weekend) {
  *first = *minimal = 1;
  *weekend = zx_list(6, 7);
  if (week_region(r,
                  " AG AS BD BR BS BT BW BZ CA CO DM DO ET GT GU HK HN ID IL IN IS JM "
                  "JP KE KH KR LA MH MM MO MT MX MZ NI NP PA PE PH PK PR PT PY SA "
                  "SG SV TH TT TW UM US VE VI WS YE ZA ZW ")) {
    *first = 7;
  }
  if (week_region(r, " AF BH DJ DZ EG IQ IR JO KW LY OM QA SD SY ")) {
    *first = 6;
  }
  if (zx_equal(r, "MV")) {
    *first = 5;
  }
  if (week_region(r,
                  " AD AT AX BE BG CH CZ DE DK EE ES FI FJ FO FR GB GF GG GI GP GR HU "
                  "IE IM IS IT JE LI LT LU MC MQ NL NO PL PT RE RU SE SJ SK SM VA ")) {
    *minimal = 4;
  }
  if (week_region(r, " BH DZ EG IL IQ JO KW LY OM QA SA SD SY YE ")) {
    *weekend = zx_list(5, 6);
  }
  if (zx_equal(r, "AF")) {
    *weekend = zx_list(4, 5);
  }
  if (zx_equal(r, "IR")) {
    *weekend = zx_list(5);
  }
  if (zx_equal(r, "IN") || zx_equal(r, "UG")) {
    *weekend = zx_list(7);
  }
}
