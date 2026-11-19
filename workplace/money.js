/* All money is stored in internal units; one unit is 300,000 yen (about one
   worker's monthly pay). Keep in step with ui::yen_per_money_unit in C++. */
(() => {
  const yenPerUnit = 300000;
  // Keep in step with finance::MunicipalFinanceSystem::infinite_cash_level (1e9):
  // a balance this large only exists when the world was created with infinite funds.
  const infiniteFromUnits = 5e8;
  const trim = (value, locale = 'en-US') => {
    const digits = value >= 100 ? 0 : value >= 10 ? 1 : 2;
    return Number(value.toFixed(digits)).toLocaleString(locale);
  };
  const unlimitedLabels = {
    'ja-JP': '∞ 無限',
    'zh-CN': '∞ 无限',
    'zh-TW': '∞ 無限',
    'ko-KR': '∞ 무제한',
    'de-DE': '∞ Unbegrenzt',
    'fr-FR': '∞ Illimité',
    'es-ES': '∞ Ilimitado',
    'es-419': '∞ Ilimitado',
    'pt-BR': '∞ Ilimitado',
    'pt-PT': '∞ Ilimitado',
    'ru-RU': '∞ Безлимит',
    'pl-PL': '∞ Bez limitu',
    'it-IT': '∞ Illimitato',
    'nl-NL': '∞ Onbeperkt',
    'tr-TR': '∞ Sınırsız',
    'uk-UA': '∞ Необмежено',
    'cs-CZ': '∞ Neomezeno',
    'hu-HU': '∞ Korlátlan',
    'ro-RO': '∞ Nelimitat',
    'bg-BG': '∞ Неограничено',
    'el-GR': '∞ Απεριόριστα',
    'sv-SE': '∞ Obegränsat',
    'da-DK': '∞ Ubegrænset',
    'fi-FI': '∞ Rajaton',
    'nb-NO': '∞ Ubegrenset',
    'th-TH': '∞ ไม่จำกัด',
    'vi-VN': '∞ Không giới hạn',
    'id-ID': '∞ Tak terbatas'
  };
  const format = (units, englishOrLocale = 'ja-JP') => {
    const locale = typeof englishOrLocale === 'boolean'
      ? (englishOrLocale ? 'en-US' : 'ja-JP')
      : String(englishOrLocale || 'ja-JP');
    const isJa = locale.toLowerCase().startsWith('ja');
    const yen = Number(String(units).replace(/,/g, '')) * yenPerUnit;
    if (yen >= infiniteFromUnits * yenPerUnit) {
      return unlimitedLabels[locale] || (isJa ? '∞ 無限' : '∞ Unlimited');
    }
    if (!Number.isFinite(yen)) {
      if (locale === 'zh-CN') return '0日元';
      if (locale === 'zh-TW') return '0日圓';
      if (locale === 'ko-KR') return '0엔';
      return isJa ? '0円' : '¥0';
    }
    const size = Math.abs(yen), sign = yen < 0 ? '-' : '';
    if (isJa) {
      if (size >= 1e12) return `${sign}${trim(size / 1e12, 'en-US')}兆円`;
      if (size >= 1e8) return `${sign}${trim(size / 1e8, 'en-US')}億円`;
      if (size >= 1e4) return `${sign}${trim(size / 1e4, 'en-US')}万円`;
      return `${sign}${Math.round(size).toLocaleString('en-US')}円`;
    }
    if (locale === 'zh-CN') {
      if (size >= 1e12) return `${sign}${trim(size / 1e12, 'zh-CN')}万亿日元`;
      if (size >= 1e8) return `${sign}${trim(size / 1e8, 'zh-CN')}亿日元`;
      if (size >= 1e4) return `${sign}${trim(size / 1e4, 'zh-CN')}万日元`;
      return `${sign}${Math.round(size).toLocaleString('zh-CN')}日元`;
    }
    if (locale === 'zh-TW') {
      if (size >= 1e12) return `${sign}${trim(size / 1e12, 'zh-TW')}兆日圓`;
      if (size >= 1e8) return `${sign}${trim(size / 1e8, 'zh-TW')}億日圓`;
      if (size >= 1e4) return `${sign}${trim(size / 1e4, 'zh-TW')}萬日圓`;
      return `${sign}${Math.round(size).toLocaleString('zh-TW')}日圓`;
    }
    if (locale === 'ko-KR') {
      if (size >= 1e12) return `${sign}${trim(size / 1e12, 'ko-KR')}조 엔`;
      if (size >= 1e8) return `${sign}${trim(size / 1e8, 'ko-KR')}억 엔`;
      if (size >= 1e4) return `${sign}${trim(size / 1e4, 'ko-KR')}만 엔`;
      return `${sign}${Math.round(size).toLocaleString('ko-KR')}엔`;
    }
    const numberLocale = locale === 'en-US' ? 'en-US' : locale;
    if (size >= 1e12) return `${sign}¥${trim(size / 1e12, numberLocale)}T`;
    if (size >= 1e9) return `${sign}¥${trim(size / 1e9, numberLocale)}B`;
    if (size >= 1e6) return `${sign}¥${trim(size / 1e6, numberLocale)}M`;
    return `${sign}¥${Math.round(size).toLocaleString(numberLocale)}`;
  };
  globalThis.formatYen = units => format(units, globalThis.MetroplexI18n?.locale || 'ja-JP');
  globalThis.formatYenIn = format;
})();
