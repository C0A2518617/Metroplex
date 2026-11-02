/* All money is stored in internal units; one unit is 300,000 yen (about one
   worker's monthly pay). Keep in step with ui::yen_per_money_unit in C++. */
(() => {
  const yenPerUnit = 300000;
  // Keep in step with finance::MunicipalFinanceSystem::infinite_cash_level (1e9):
  // a balance this large only exists when the world was created with infinite funds.
  const infiniteFromUnits = 5e8;
  const trim = value => {
    const digits = value >= 100 ? 0 : value >= 10 ? 1 : 2;
    return Number(value.toFixed(digits)).toLocaleString('en-US');
  };
  const format = (units, english) => {
    const yen = Number(String(units).replace(/,/g, '')) * yenPerUnit;
    if (yen >= infiniteFromUnits * yenPerUnit) return english ? '∞ Unlimited' : '∞ 無限';
    if (!Number.isFinite(yen)) return english ? '¥0' : '0円';
    const size = Math.abs(yen), sign = yen < 0 ? '-' : '';
    if (english) {
      if (size >= 1e12) return `${sign}¥${trim(size / 1e12)}T`;
      if (size >= 1e9) return `${sign}¥${trim(size / 1e9)}B`;
      if (size >= 1e6) return `${sign}¥${trim(size / 1e6)}M`;
      return `${sign}¥${Math.round(size).toLocaleString('en-US')}`;
    }
    if (size >= 1e12) return `${sign}${trim(size / 1e12)}兆円`;
    if (size >= 1e8) return `${sign}${trim(size / 1e8)}億円`;
    if (size >= 1e4) return `${sign}${trim(size / 1e4)}万円`;
    return `${sign}${Math.round(size).toLocaleString('en-US')}円`;
  };
  globalThis.formatYen = units => format(units, globalThis.MetroplexI18n?.locale === 'en-US');
  globalThis.formatYenIn = format;
})();
