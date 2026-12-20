/* Vitrine: libchdr's bundled miniz is replaced by Vitrine's own (vcpkg's miniz, the same library); its zlib codec
   includes this path, so the header forwards to the installed one. */
#include <miniz.h>
