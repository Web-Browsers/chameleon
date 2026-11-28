
mergeInto(LibraryManager.library, {
  _emscripten_lookup_name__proxy: 'sync',
  _emscripten_lookup_name__deps: ['$UTF8ToString', '$DNS', '$inetPton4'],
  _emscripten_lookup_name: function (name) {
    return inetPton4(DNS.lookup_name(UTF8ToString(name)));
  },

  $WISP__deps: ['$DNS'],
  $WISP: {
    conn: null,
    ensureConn: function () {
      if (WISP.conn) return WISP.conn;
      var url = (typeof Module !== 'undefined') && Module.wispUrl;
      if (!url) { err('[wisp] Module.wispUrl unset; networking disabled'); return null; }
      var Ctor = (typeof Module !== 'undefined') && Module.WispClientConnection;
      if (!Ctor) { err('[wisp] Module.WispClientConnection unset; networking disabled'); return null; }
      if (url[url.length - 1] !== '/') url += '/';
      var conn = { client: null, ready: false, pending: [], streams: {} };
      var client = new Ctor(url);
      conn.client = client;
      client.onopen = function () {
        conn.ready = true;
        var p = conn.pending; conn.pending = [];
        for (var i = 0; i < p.length; i++) { try { p[i](); } catch (e) {} }
      };
      var teardown = function (errno) {
        conn.ready = false;
        var ids = Object.keys(conn.streams);
        for (var i = 0; i < ids.length; i++) {
          var id = ids[i] >>> 0;
          try { errno ? _wisp_set_error(id, errno) : _wisp_set_eof(id); } catch (e) {}
        }
        conn.streams = {};
        var p = conn.pending; conn.pending = [];
        for (var j = 0; j < p.length; j++) { try { p[j](errno || 111                   ); } catch (e) {} }
      };
      client.onclose = function () { teardown(0); };
      client.onerror = function () { teardown(111                   ); };
      WISP.conn = conn;
      return conn;
    },
    doConnect: function (id, ipBe, port) {
      var conn = WISP.ensureConn();
      if (!conn) { try { _wisp_set_error(id, 111                   ); } catch (e) {} return; }
      var dotted = (ipBe & 0xff) + '.' + ((ipBe >>> 8) & 0xff) + '.' +
                   ((ipBe >>> 16) & 0xff) + '.' + ((ipBe >>> 24) & 0xff);
      var host = dotted;
      try { if (DNS.lookup_addr) { var nm = DNS.lookup_addr(dotted); if (nm) host = nm; } } catch (e) {}
      var go = function (failed) {
        if (failed) { try { _wisp_set_error(id, failed); } catch (e) {} return; }
        var stream;
        try { stream = conn.client.create_stream(host, port & 0xffff); }
        catch (e) { err('[wisp] create_stream failed: ' + e); try { _wisp_set_error(id, 111); } catch (e2) {} return; }
        conn.streams[id] = stream;
        stream.onmessage = function (bytes) {
          var u8 = (bytes instanceof Uint8Array) ? bytes : new Uint8Array(bytes);
          var n = u8.length;
          if (n > 0) {
            var ptr = _malloc(n);
            HEAPU8.set(u8, ptr);
            try { _wisp_deliver(id, ptr, n); } finally { _free(ptr); }
          }
        };
        stream.onclose = function () {
          if (conn.streams[id]) { delete conn.streams[id]; try { _wisp_set_eof(id); } catch (e) {} }
        };
        try { _wisp_set_connected(id); } catch (e) {}
      };
      if (conn.ready) go(); else conn.pending.push(go);
    },
    doSend: function (id, ptr, len) {
      var conn = WISP.conn;
      if (!conn) return;
      var stream = conn.streams[id];
      if (!stream) return;
      stream.send(HEAPU8.slice(ptr, ptr + len));
    },
    doClose: function (id) {
      var conn = WISP.conn;
      if (!conn) return;
      var stream = conn.streams[id];
      if (!stream) return;
      delete conn.streams[id];
      try { stream.close(); } catch (e) {}
    },
  },

  wisp_open__proxy: 'sync',
  wisp_open__deps: ['$WISP'],
  wisp_open: function (id) { WISP.ensureConn(); },

  wisp_connect__proxy: 'sync',
  wisp_connect__deps: ['$WISP'],
  wisp_connect: function (id, ipBe, port) { WISP.doConnect(id >>> 0, ipBe >>> 0, port >>> 0); },

  wisp_send__proxy: 'sync',
  wisp_send__deps: ['$WISP'],
  wisp_send: function (id, ptr, len) { WISP.doSend(id >>> 0, ptr, len); },

  wisp_close__proxy: 'sync',
  wisp_close__deps: ['$WISP'],
  wisp_close: function (id) { WISP.doClose(id >>> 0); },
});
