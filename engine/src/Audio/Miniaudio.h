#pragma once

// miniaudio (third_party/include/miniaudio). Ayarlar, onu include eden her dosyada aynı olmalı (yapıların düzeni bunlara bağlı):
// miniaudio.h'ı doğrudan değil, bu başlığı include edin. Yalnızca Audio/ altındaki kaynak dosyaları görür; motorun geri
// kalanı ve kullanıcı başlıkları miniaudio görmez.
//
//   MA_NO_RESOURCE_MANAGER: ses dosyalarını asset yöneticisi yükler; miniaudio'nun kendi yükleyicisi (ve iş parçacıkları) kapalı.
//   MA_NO_ENCODING, MA_NO_GENERATION: ses dosyası yazma ve sentez kullanılmıyor.
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include <miniaudio/miniaudio.h>
