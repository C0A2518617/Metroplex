// Node UI checks run page scripts in vm contexts; give those contexts formatYen.
const vm = require('node:vm');
require('../workplace/money.js');

const withMoney = context => Object.assign(context, { formatYen: globalThis.formatYen });
const { createContext, runInNewContext } = vm;
vm.createContext = (context, ...rest) => createContext(withMoney(context), ...rest);
vm.runInNewContext = (code, context, ...rest) => runInNewContext(code, withMoney(context), ...rest);
