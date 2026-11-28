const g = globalThis;
if ( typeof g.self === 'undefined' ) { g.self = g; }
if ( typeof g.vAPI === 'undefined' ) {
    g.vAPI = {
        canWASM: false,
        localStorage: { getItem() { return null; }, setItem() {}, removeItem() {} },
        webextFlavor: { env: [], soup: new Set(['firefox', 'webext']) },
    };
}
if ( typeof g.CSS === 'undefined' ) { g.CSS = { supports() { return false; } }; }
