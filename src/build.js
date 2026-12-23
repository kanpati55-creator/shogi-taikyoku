// src/engine.js と src/page.html を1つの index.html にまとめる。 node src/build.js で実行
const fs = require('fs'), path = require('path'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8');
fs.writeFileSync(path.join(__dirname, '../index.html'), r('page.html').replace('/*ENGINE*/', () => '\n' + r('engine.js')));
console.log('index.html を作りました');
