file(READ "${input}" bytes HEX)
string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
file(WRITE "${output}" "static const unsigned char ${symbol}[]={${bytes}};\n")
