#!/usr/bin/env python3
"""Makes the table that the loader resolves libcobalt.so's imports with."""
import sys

names = sorted(open(sys.argv[1]).read().split())
print('#include "image.h"\nextern "C" {')
print("\n".join(f"extern const char {name}[];" for name in names))
print("}\nconst ImportedSymbol kImportedSymbols[] = {")
print("\n".join(f'    {{"{name}", {name}}},' for name in names))
print("};\nconst size_t kImportedSymbolCount = sizeof(kImportedSymbols) / sizeof(kImportedSymbols[0]);")
