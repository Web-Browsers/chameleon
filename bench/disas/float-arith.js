function fma(a, b) { return a * 0.5 + b * 0.25; }
let s = 0.0;
for (let i = 0; i < 300000; i++) s = fma(s, i) * 0.999;
print('s=' + s);
