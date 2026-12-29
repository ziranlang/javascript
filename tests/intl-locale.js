function check(value, label) {
  if (!value) {
    throw new Error(label);
  }
}

const gb = new Intl.Locale("en-GB");
check(gb.getCalendars()[0] === "gregory", "calendar");
check(gb.getCollations().includes("emoji"), "collations");
check(gb.getHourCycles()[0] === "h23", "hour cycle");
check(gb.getNumberingSystems().join() === "latn", "digits");
check(gb.getTimeZones().includes("Europe/London"), "regional zones");
check(new Intl.Locale("en").getTimeZones() === undefined, "no region");
check(new Intl.Locale("ar").getTextInfo().direction === "rtl", "likely script");
check(new Intl.Locale("ar-Latn").getTextInfo().direction === "ltr", "explicit script");
const week = gb.getWeekInfo();
check(week.firstDay === 1 && week.weekend.join() === "6,7", "week");
week.weekend.pop();
check(gb.getWeekInfo().weekend.length === 2, "weekend isolation");
const us = new Intl.Locale("en-US", { firstDayOfWeek: 3 });
check(us.firstDayOfWeek === "wed" && us.getWeekInfo().firstDay === 3, "weekday option");
const custom = new Intl.Locale("en-GB-u-ca-japanese-co-phonebk-hc-h11-nu-arab");
check(
  custom.getCalendars().join() === "japanese" &&
    custom.getCollations().join() === "phonebk",
  "keywords"
);
check(
  custom.getHourCycles().join() === "h11" &&
    custom.getNumberingSystems().join() === "arab",
  "preferences"
);
check(
  new Intl.Locale("en-GB-u-rg-uszzzz").getWeekInfo().firstDay === 7,
  "region override"
);
check(new Intl.Locale("th").getCalendars()[0] === "buddhist", "likely region");
check(new Intl.Locale("de").getCollations().includes("phonebk"), "German collation");
check(new Intl.Locale("ar-Arab").getCollations().includes("compat"), "Arabic script");
check(
  !new Intl.Locale("ar-Latn-EG").getCollations().includes("compat"),
  "Latin script"
);
check(
  !new Intl.Locale("de-Cyrl").getCollations().includes("phonebk"),
  "Cyrillic script"
);
check(
  new Intl.Locale("zh-Hant").getCollations().includes("zhuyin"),
  "Traditional Chinese"
);
let rejected = 0;
try {
  gb.getWeekInfo.call({});
} catch (e) {
  if (e instanceof TypeError) {
    rejected++;
  }
}
try {
  new Intl.Locale("en", { firstDayOfWeek: 8 });
} catch (e) {
  if (e instanceof RangeError) {
    rejected++;
  }
}
check(rejected === 2, "invalid receivers and options");
