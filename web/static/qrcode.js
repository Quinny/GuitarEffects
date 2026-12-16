// Minimal, dependency-free offline ISO/IEC 18004 QR Code encoder for URLs.
// Supports Byte mode up to 106 UTF-8 bytes (Versions 1-M, 2-M, 3-M, 4-L, 5-L)
// and outputs SVG path geometry so no external network requests are needed.
(function (root) {
  'use strict';

  // Single-block QR versions (formatBits: M = 0, L = 1).
  var VERSIONS = [
    { version: 1, size: 21, dataCw: 16, eccCw: 10, formatBits: 0, align: [] },
    { version: 2, size: 25, dataCw: 28, eccCw: 16, formatBits: 0, align: [18] },
    { version: 3, size: 29, dataCw: 44, eccCw: 26, formatBits: 0, align: [22] },
    { version: 4, size: 33, dataCw: 80, eccCw: 20, formatBits: 1, align: [26] },
    { version: 5, size: 37, dataCw: 108, eccCw: 26, formatBits: 1, align: [30] }
  ];

  function toUtf8Bytes(str) {
    if (typeof TextEncoder !== 'undefined') {
      return Array.prototype.slice.call(new TextEncoder().encode(str));
    }
    var utf8 = unescape(encodeURIComponent(str));
    var out = [];
    for (var i = 0; i < utf8.length; i++) {
      out.push(utf8.charCodeAt(i));
    }
    return out;
  }

  function gfMultiply(x, y) {
    var z = 0;
    for (var i = 7; i >= 0; i--) {
      z = (z << 1) ^ ((z >>> 7) * 0x11d);
      z ^= ((y >>> i) & 1) * x;
    }
    return z;
  }

  function rsComputeDivisor(degree) {
    var result = [];
    for (var k = 0; k < degree; k++) {
      result.push(0);
    }
    result[degree - 1] = 1;
    var root = 1;
    for (var i = 0; i < degree; i++) {
      for (var j = 0; j < degree; j++) {
        result[j] = gfMultiply(result[j], root);
        if (j + 1 < degree) {
          result[j] ^= result[j + 1];
        }
      }
      root = gfMultiply(root, 0x02);
    }
    return result;
  }

  function rsComputeRemainder(data, divisor) {
    var result = [];
    for (var k = 0; k < divisor.length; k++) {
      result.push(0);
    }
    for (var i = 0; i < data.length; i++) {
      var factor = data[i] ^ result.shift();
      result.push(0);
      for (var j = 0; j < divisor.length; j++) {
        result[j] ^= gfMultiply(divisor[j], factor);
      }
    }
    return result;
  }

  function maskBit(mask, x, y) {
    switch (mask) {
      case 0: return (x + y) % 2 === 0;
      case 1: return y % 2 === 0;
      case 2: return x % 3 === 0;
      case 3: return (x + y) % 3 === 0;
      case 4: return (Math.floor(y / 2) + Math.floor(x / 3)) % 2 === 0;
      case 5: return ((x * y) % 2) + ((x * y) % 3) === 0;
      case 6: return (((x * y) % 2) + ((x * y) % 3)) % 2 === 0;
      case 7: return (((x + y) % 2) + ((x * y) % 3)) % 2 === 0;
      default: return false;
    }
  }

  function finderPenaltyCountPatterns(runHistory, size) {
    var n = runHistory[1];
    var core = n > 0 &&
      runHistory[2] === n &&
      runHistory[3] === n * 3 &&
      runHistory[4] === n &&
      runHistory[5] === n;
    return (core && runHistory[0] >= n * 4 && runHistory[6] >= n ? 1 : 0) +
           (core && runHistory[6] >= n * 4 && runHistory[0] >= n ? 1 : 0);
  }

  function finderPenaltyTerminateAndCount(currentRunColor, currentRunLength, runHistory, size) {
    if (currentRunColor) {
      finderPenaltyAddHistory(currentRunLength, runHistory, size);
      currentRunLength = 0;
    }
    currentRunLength += size;
    finderPenaltyAddHistory(currentRunLength, runHistory, size);
    return finderPenaltyCountPatterns(runHistory, size);
  }

  function finderPenaltyAddHistory(currentRunLength, runHistory, size) {
    if (runHistory[0] === 0) {
      currentRunLength += size;
    }
    runHistory.pop();
    runHistory.unshift(currentRunLength);
  }

  function computePenaltyScore(modules, size) {
    var result = 0;

    // Adjacent modules in row having same color, and finder-like patterns.
    for (var y = 0; y < size; y++) {
      var runColor = false;
      var runX = 0;
      var runHistory = [0, 0, 0, 0, 0, 0, 0];
      for (var x = 0; x < size; x++) {
        if (modules[y][x] === runColor) {
          runX++;
          if (runX === 5) {
            result += 3;
          } else if (runX > 5) {
            result++;
          }
        } else {
          finderPenaltyAddHistory(runX, runHistory, size);
          if (!runColor) {
            result += finderPenaltyCountPatterns(runHistory, size) * 40;
          }
          runColor = modules[y][x];
          runX = 1;
        }
      }
      result += finderPenaltyTerminateAndCount(runColor, runX, runHistory, size) * 40;
    }

    // Adjacent modules in column having same color, and finder-like patterns.
    for (var cx = 0; cx < size; cx++) {
      var cRunColor = false;
      var runY = 0;
      var cRunHistory = [0, 0, 0, 0, 0, 0, 0];
      for (var cy = 0; cy < size; cy++) {
        if (modules[cy][cx] === cRunColor) {
          runY++;
          if (runY === 5) {
            result += 3;
          } else if (runY > 5) {
            result++;
          }
        } else {
          finderPenaltyAddHistory(runY, cRunHistory, size);
          if (!cRunColor) {
            result += finderPenaltyCountPatterns(cRunHistory, size) * 40;
          }
          cRunColor = modules[cy][cx];
          runY = 1;
        }
      }
      result += finderPenaltyTerminateAndCount(cRunColor, runY, cRunHistory, size) * 40;
    }

    // 2x2 blocks of modules having same color.
    for (var by = 0; by < size - 1; by++) {
      for (var bx = 0; bx < size - 1; bx++) {
        var color = modules[by][bx];
        if (color === modules[by][bx + 1] &&
            color === modules[by + 1][bx] &&
            color === modules[by + 1][bx + 1]) {
          result += 3;
        }
      }
    }

    // Balance of dark and light modules.
    var dark = 0;
    for (var dy = 0; dy < size; dy++) {
      for (var dx = 0; dx < size; dx++) {
        if (modules[dy][dx]) {
          dark++;
        }
      }
    }
    var total = size * size;
    var k = Math.ceil(Math.abs(dark * 20 - total * 10) / total) - 1;
    if (k > 0) {
      result += k * 10;
    }
    return result;
  }

  function encode(text, quietZone) {
    var border = typeof quietZone === 'number' ? quietZone : 4;
    var bytes = toUtf8Bytes(String(text || ''));

    var cfg = null;
    for (var v = 0; v < VERSIONS.length; v++) {
      if (bytes.length + 2 <= VERSIONS[v].dataCw) {
        cfg = VERSIONS[v];
        break;
      }
    }
    if (!cfg) {
      return null;
    }

    // Pack Byte-mode segment (mode 0100 + 8-bit byte count + payload + padding).
    var bitBuf = [];
    function appendBits(val, len) {
      for (var i = len - 1; i >= 0; i--) {
        bitBuf.push((val >>> i) & 1);
      }
    }
    appendBits(0x4, 4);
    appendBits(bytes.length, 8);
    for (var b = 0; b < bytes.length; b++) {
      appendBits(bytes[b], 8);
    }
    var capacityBits = cfg.dataCw * 8;
    appendBits(0, Math.min(4, capacityBits - bitBuf.length));
    appendBits(0, (8 - (bitBuf.length % 8)) % 8);
    for (var padByte = 0xec; bitBuf.length < capacityBits; padByte ^= (0xec ^ 0x11)) {
      appendBits(padByte, 8);
    }

    var dataCodewords = [];
    for (var bi = 0; bi < bitBuf.length; bi += 8) {
      var cw = 0;
      for (var bj = 0; bj < 8; bj++) {
        cw = (cw << 1) | bitBuf[bi + bj];
      }
      dataCodewords.push(cw);
    }

    var eccCodewords = rsComputeRemainder(dataCodewords, rsComputeDivisor(cfg.eccCw));
    var allCodewords = dataCodewords.concat(eccCodewords);

    var size = cfg.size;
    var modules = [];
    var isFunction = [];
    for (var r = 0; r < size; r++) {
      var modRow = [];
      var fnRow = [];
      for (var c = 0; c < size; c++) {
        modRow.push(false);
        fnRow.push(false);
      }
      modules.push(modRow);
      isFunction.push(fnRow);
    }

    function setFunctionModule(x, y, isDark) {
      modules[y][x] = isDark;
      isFunction[y][x] = true;
    }

    function drawFinderPattern(cx, cy) {
      for (var dy = -4; dy <= 4; dy++) {
        for (var dx = -4; dx <= 4; dx++) {
          var xx = cx + dx;
          var yy = cy + dy;
          if (xx >= 0 && xx < size && yy >= 0 && yy < size) {
            var dist = Math.max(Math.abs(dx), Math.abs(dy));
            setFunctionModule(xx, yy, dist !== 2 && dist !== 4);
          }
        }
      }
    }

    function drawFormatBits(mask) {
      var data = (cfg.formatBits << 3) | mask;
      var rem = data;
      for (var i = 0; i < 10; i++) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
      }
      var bits = ((data << 10) | rem) ^ 0x5412;

      for (var j = 0; j <= 5; j++) {
        setFunctionModule(8, j, ((bits >>> j) & 1) !== 0);
      }
      setFunctionModule(8, 7, ((bits >>> 6) & 1) !== 0);
      setFunctionModule(8, 8, ((bits >>> 7) & 1) !== 0);
      setFunctionModule(7, 8, ((bits >>> 8) & 1) !== 0);
      for (var k = 9; k < 15; k++) {
        setFunctionModule(14 - k, 8, ((bits >>> k) & 1) !== 0);
      }

      for (var m = 0; m < 8; m++) {
        setFunctionModule(size - 1 - m, 8, ((bits >>> m) & 1) !== 0);
      }
      for (var n = 8; n < 15; n++) {
        setFunctionModule(8, size - 15 + n, ((bits >>> n) & 1) !== 0);
      }
      setFunctionModule(8, size - 8, true);
    }

    // Timing patterns.
    for (var ti = 0; ti < size; ti++) {
      setFunctionModule(6, ti, ti % 2 === 0);
      setFunctionModule(ti, 6, ti % 2 === 0);
    }

    // Three corner finder patterns + separators.
    drawFinderPattern(3, 3);
    drawFinderPattern(size - 4, 3);
    drawFinderPattern(3, size - 4);

    // Alignment pattern (Versions 2..5 have a single bottom-right center).
    for (var ai = 0; ai < cfg.align.length; ai++) {
      var acx = cfg.align[ai];
      var acy = cfg.align[ai];
      for (var ady = -2; ady <= 2; ady++) {
        for (var adx = -2; adx <= 2; adx++) {
          setFunctionModule(
            acx + adx,
            acy + ady,
            Math.max(Math.abs(adx), Math.abs(ady)) !== 1
          );
        }
      }
    }

    // Reserve format-bit slots before zig-zag codeword placement.
    drawFormatBits(0);

    // Zig-zag codeword placement from bottom-right.
    var bitIdx = 0;
    var totalBits = allCodewords.length * 8;
    for (var right = size - 1; right >= 1; right -= 2) {
      if (right === 6) {
        right = 5;
      }
      var upward = ((right + 1) & 2) === 0;
      for (var vert = 0; vert < size; vert++) {
        var y = upward ? (size - 1 - vert) : vert;
        for (var j = 0; j < 2; j++) {
          var x = right - j;
          if (!isFunction[y][x]) {
            var dark = false;
            if (bitIdx < totalBits) {
              dark = ((allCodewords[bitIdx >>> 3] >>> (7 - (bitIdx & 7))) & 1) !== 0;
              bitIdx++;
            }
            modules[y][x] = dark;
          }
        }
      }
    }

    function applyMask(mask) {
      for (var my = 0; my < size; my++) {
        for (var mx = 0; mx < size; mx++) {
          if (!isFunction[my][mx] && maskBit(mask, mx, my)) {
            modules[my][mx] = !modules[my][mx];
          }
        }
      }
    }

    var bestMask = 0;
    var minPenalty = Infinity;
    for (var msk = 0; msk < 8; msk++) {
      applyMask(msk);
      drawFormatBits(msk);
      var penalty = computePenaltyScore(modules, size);
      if (penalty < minPenalty) {
        minPenalty = penalty;
        bestMask = msk;
      }
      applyMask(msk); // Undo mask
    }

    applyMask(bestMask);
    drawFormatBits(bestMask);

    var pathParts = [];
    for (var py = 0; py < size; py++) {
      for (var px = 0; px < size; px++) {
        if (modules[py][px]) {
          pathParts.push('M' + (px + border) + ',' + (py + border) + 'h1v1h-1z');
        }
      }
    }

    return {
      version: cfg.version,
      size: size,
      mask: bestMask,
      viewSize: size + border * 2,
      modules: modules,
      pathData: pathParts.join('')
    };
  }

  var api = { encode: encode };
  if (typeof module !== 'undefined' && module.exports) {
    module.exports = api;
  }
  if (root) {
    root.QrCode = api;
  }
})(typeof window !== 'undefined' ? window : this);
