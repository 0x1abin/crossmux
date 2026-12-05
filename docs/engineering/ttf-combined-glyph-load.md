# Combined TTF glyph loading

The adapter uses the SDK combined metrics/raster operation to avoid a second outline load per uncached glyph. It preserves the existing independent metrics-success semantics, fractional metric conversion, bitmap packing and fallback behavior. It adds no cache or allocation.

Depends on FreeInk SDK PR https://github.com/0x1abin/freeink-sdk/pull/59 and pins its tested commit. The upstream SDK URL remains unchanged; merge the SDK PR before this adapter PR so recursive checkouts can fetch the pin.

The TtfFaceSharing host target compares metrics and packed pixels across regular/bold/italic/bold-italic under ASan/UBSan. SDK parity tests cover resident/streamed input, variable/CFF fonts and hinting modes. These host results establish equivalent output; measure on-device page turns separately.
