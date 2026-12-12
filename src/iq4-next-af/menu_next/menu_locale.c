/* Small local dictionary for the five menu rows. No global app localization hooks. */
#include "menu_locale.h"
#include <stdatomic.h>
#include <string.h>
static atomic_int chinese = 1;
static const struct { const char *en, *zh; } words[] = {
#define LABEL(en, zh) {en, zh},
#define FEATURE(id, en, zh) LABEL(en, zh)
#include "../../iq4-unified/locale/local.def"
#undef FEATURE
#undef LABEL
    {" (not ready)", "（未就绪）"}
};
int iq4n_locale_set_chinese(int enabled) {
    if (enabled != 0 && enabled != 1) return -1;
    atomic_store_explicit(&chinese,enabled,memory_order_release);
    return 0;
}
const char *iq4n_locale_text(const char *en) {
    if (!en) return "";
    if (atomic_load_explicit(&chinese,memory_order_acquire))
        for (size_t i=0;i<sizeof words/sizeof words[0];i++)
            if (!strcmp(words[i].en,en)) return words[i].zh;
    return en;
}
const char *iq4n_locale_feature(unsigned id) {
    switch (id) {
#define LABEL(en, zh)
#define FEATURE(number, en, zh) case number: return iq4n_locale_text(en);
#include "../../iq4-unified/locale/local.def"
#undef FEATURE
#undef LABEL
    default: return "";
    }
}
