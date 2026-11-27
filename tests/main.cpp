// doctest'in main() fonksiyonu burada üretilir. Test dosyaları yalnızca <doctest/doctest.h>'i include eder.
// Kullanım: tests.exe                 -> bütün testler
//           tests.exe -tc="*Pool*"    -> isme göre filtre
//           tests.exe -s              -> başarılı assert'leri de göster
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
