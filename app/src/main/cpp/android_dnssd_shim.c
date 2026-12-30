/*
 * Android dnssd.h implementation, registration via NsdManager
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>

#include "dnssd.h"
#include "dnssdint.h"
#include "global.h"
#include "utils.h"
#include "ap2_hap_service.h"

#define MAX_SERVNAME 256
#define MAX_TXT_ENTRIES 32
#define MAX_TXT_KEY 32
#define MAX_TXT_VAL 128

typedef struct {
    char key[MAX_TXT_KEY];
    char val[MAX_TXT_VAL];
} txt_entry_t;

typedef struct {
    txt_entry_t entries[MAX_TXT_ENTRIES];
    int count;
} txt_record_t;

struct dnssd_s {
    txt_record_t raop_record;
    txt_record_t airplay_record;

    char *name;
    int name_len;
    char *hw_addr;
    int hw_addr_len;
    char *pk;

    uint32_t features1;
    uint32_t features2;
    unsigned char pin_pw;

    char codec_cn[16]; /* dynamic "cn" value, e.g. "0,1,2,3" */
    char model[64];

    int homekit_enabled;
    char hk_pi[64];
    char hk_manufacturer[64];
    char hk_serial[64];
    char hk_firmware[32];

    char raop_servname[MAX_SERVNAME];
};

static void _txt_set(txt_record_t *rec, const char *key, const char *val) {
    for (int i = 0; i < rec->count; i++) {
        if (strcmp(rec->entries[i].key, key) == 0) {
            strncpy(rec->entries[i].val, val, MAX_TXT_VAL - 1);
            return;
        }
    }
    if (rec->count < MAX_TXT_ENTRIES) {
        strncpy(rec->entries[rec->count].key, key, MAX_TXT_KEY - 1);
        strncpy(rec->entries[rec->count].val, val, MAX_TXT_VAL - 1);
        rec->count++;
    }
}

dnssd_t *
dnssd_init(const char *name, int name_len, const char *hw_addr, int hw_addr_len, int *error, unsigned char pin_pw)
{
    if (error) *error = DNSSD_ERROR_NOERROR;
    dnssd_t *dnssd = (dnssd_t *) calloc(1, sizeof(dnssd_t));
    if (dnssd) {
        dnssd->name = strndup(name, name_len);
        dnssd->hw_addr = malloc(hw_addr_len);
    }
    if (!dnssd || !dnssd->name || !dnssd->hw_addr) {
        dnssd_destroy(dnssd);
        if (error) *error = DNSSD_ERROR_OUTOFMEM;
        return NULL;
    }
    dnssd->name_len = name_len;
    memcpy(dnssd->hw_addr, hw_addr, hw_addr_len);
    dnssd->hw_addr_len = hw_addr_len;
    dnssd->features1 = (uint32_t) strtoul(FEATURES_1, NULL, 16);
    dnssd->features2 = (uint32_t) strtoul(FEATURES_2, NULL, 16);
    dnssd->pin_pw = pin_pw;
    strncpy(dnssd->codec_cn, RAOP_CN, sizeof(dnssd->codec_cn) - 1);
    strncpy(dnssd->model, GLOBAL_MODEL, sizeof(dnssd->model) - 1);
    dnssd->model[sizeof(dnssd->model) - 1] = '\0';
    return dnssd;
}

void
dnssd_destroy(dnssd_t *dnssd)
{
    if (dnssd) {
        free(dnssd->name);
        free(dnssd->hw_addr);
        free(dnssd);
    }
}

int
dnssd_register_raop(dnssd_t *dnssd, unsigned short port)
{
    char features[22] = {0};
    assert(dnssd);

    if (dnssd->homekit_enabled) {
        snprintf(features, sizeof(features), "0x%X,0x%X", 0x401D4A00U, 0x1C340U);
    } else {
        snprintf(features, sizeof(features), "0x%X,0x%X", dnssd->features1, dnssd->features2);
    }

    txt_record_t *rec = &dnssd->raop_record;
    rec->count = 0;

    _txt_set(rec, "ch", RAOP_CH);
    _txt_set(rec, "cn", dnssd->codec_cn);
    _txt_set(rec, "da", RAOP_DA);
    _txt_set(rec, "et", RAOP_ET);
    _txt_set(rec, "vv", RAOP_VV);
    _txt_set(rec, "ft", features);
    _txt_set(rec, "am", dnssd->model[0] ? dnssd->model : GLOBAL_MODEL);
    _txt_set(rec, "md", RAOP_MD);
    _txt_set(rec, "rhd", RAOP_RHD);

    if (dnssd->homekit_enabled) {
        _txt_set(rec, "pw", "false");
        _txt_set(rec, "sf", ap2_hap_service_has_admin() ? "0x404" : "0x4");
    } else switch (dnssd->pin_pw) {
    case 2:
    case 3:
        _txt_set(rec, "pw", "true");
        _txt_set(rec, "sf", "0x84");
        break;
    case 1:
        _txt_set(rec, "pw", "true");
        _txt_set(rec, "sf", "0x8c");
        break;
    default:
        _txt_set(rec, "pw", "false");
        _txt_set(rec, "sf", RAOP_SF);
        break;
    }

    _txt_set(rec, "sr", RAOP_SR);
    _txt_set(rec, "ss", RAOP_SS);
    _txt_set(rec, "sv", RAOP_SV);
    _txt_set(rec, "tp", RAOP_TP);
    _txt_set(rec, "txtvers", RAOP_TXTVERS);
    _txt_set(rec, "vs", dnssd->homekit_enabled ? "366.0" : RAOP_VS);
    _txt_set(rec, "vn", RAOP_VN);
    char hk_pk[65] = {0};
    if (dnssd->homekit_enabled && ap2_hap_service_get_pk_hex(hk_pk)) {
        _txt_set(rec, "pk", hk_pk);
    } else if (dnssd->pk) {
        _txt_set(rec, "pk", dnssd->pk);
    }

    /* Build service name: HW@Name */
    if (utils_hwaddr_raop(dnssd->raop_servname, sizeof(dnssd->raop_servname),
                          dnssd->hw_addr, dnssd->hw_addr_len) < 0) {
        return -1;
    }
    strncat(dnssd->raop_servname, "@", sizeof(dnssd->raop_servname) - strlen(dnssd->raop_servname) - 1);
    strncat(dnssd->raop_servname, dnssd->name, sizeof(dnssd->raop_servname) - strlen(dnssd->raop_servname) - 1);
    return 0;
}

int
dnssd_register_airplay(dnssd_t *dnssd, unsigned short port)
{
    char device_id[3 * MAX_HWADDR_LEN];
    char features[22] = {0};
    assert(dnssd);

    if (dnssd->homekit_enabled) {
        snprintf(features, sizeof(features), "0x%X,0x%X", 0x401D4A00U, 0x1C340U);
    } else {
        snprintf(features, sizeof(features), "0x%X,0x%X", dnssd->features1, dnssd->features2);
    }

    if (dnssd->homekit_enabled && dnssd->hw_addr_len == 6) {
        snprintf(device_id, sizeof(device_id), "%02X:%02X:%02X:%02X:%02X:%02X",
                 (unsigned char)dnssd->hw_addr[0], (unsigned char)dnssd->hw_addr[1],
                 (unsigned char)dnssd->hw_addr[2], (unsigned char)dnssd->hw_addr[3],
                 (unsigned char)dnssd->hw_addr[4], (unsigned char)dnssd->hw_addr[5]);
    } else if (utils_hwaddr_airplay(device_id, sizeof(device_id), dnssd->hw_addr, dnssd->hw_addr_len) < 0) {
        return -1;
    }

    txt_record_t *rec = &dnssd->airplay_record;
    rec->count = 0;

    _txt_set(rec, "deviceid", device_id);
    _txt_set(rec, "features", features);

    if (dnssd->homekit_enabled) {
        _txt_set(rec, "flags", ap2_hap_service_has_admin() ? "0x404" : "0x4");
    } else {
        switch (dnssd->pin_pw) {
        case 1:
        case 2:
        case 3:
            _txt_set(rec, "pw", "true");
            break;
        default:
            _txt_set(rec, "pw", "false");
            break;
        }
        _txt_set(rec, "flags", "0x4");
    }
    _txt_set(rec, "model", dnssd->model[0] ? dnssd->model : GLOBAL_MODEL);
    char hk_pk[65] = {0};
    if (dnssd->homekit_enabled && ap2_hap_service_get_pk_hex(hk_pk)) {
        _txt_set(rec, "pk", hk_pk);
    } else if (dnssd->pk) {
        _txt_set(rec, "pk", dnssd->pk);
    }
    _txt_set(rec, "pi", (dnssd->homekit_enabled && dnssd->hk_pi[0]) ? dnssd->hk_pi : AIRPLAY_PI);
    _txt_set(rec, "srcvers", dnssd->homekit_enabled ? "366.0" : AIRPLAY_SRCVERS);
    _txt_set(rec, "vv", AIRPLAY_VV);
    if (dnssd->homekit_enabled) {
        const char *gid = dnssd->hk_pi[0] ? dnssd->hk_pi : device_id;
        _txt_set(rec, "acl", "0");
        _txt_set(rec, "gid", gid);
        _txt_set(rec, "igl", "0");
        _txt_set(rec, "isGroupLeader", "0");
        _txt_set(rec, "gcgl", "0");
        _txt_set(rec, "rsf", "0x0");
        _txt_set(rec, "manufacturer", dnssd->hk_manufacturer[0] ? dnssd->hk_manufacturer : "AirPlay Android");
        _txt_set(rec, "serialNumber", dnssd->hk_serial[0] ? dnssd->hk_serial : device_id);
        _txt_set(rec, "fv", dnssd->hk_firmware[0] ? dnssd->hk_firmware : "1.0.0");
        _txt_set(rec, "protovers", "1.1");
    }
    return 0;
}

/* unregisters with NsdManager */
void dnssd_unregister_raop(dnssd_t *dnssd) {}
void dnssd_unregister_airplay(dnssd_t *dnssd) {}

const char *dnssd_get_raop_txt(dnssd_t *dnssd, int *length) {
    if (length) *length = 0;
    return NULL;
}

const char *dnssd_get_airplay_txt(dnssd_t *dnssd, int *length) {
    if (length) *length = 0;
    return NULL;
}

const char *dnssd_get_name(dnssd_t *dnssd, int *length) {
    *length = dnssd->name_len;
    return dnssd->name;
}

const char *dnssd_get_hw_addr(dnssd_t *dnssd, int *length) {
    *length = dnssd->hw_addr_len;
    return dnssd->hw_addr;
}

void dnssd_set_pk(dnssd_t *dnssd, char *pk_str) {
    dnssd->pk = pk_str;
}

void dnssd_set_airplay_features(dnssd_t *dnssd, int bit, int val) {
    if (bit < 0 || bit > 63 || val < 0 || val > 1) return;
    uint32_t *features = bit < 32 ? &dnssd->features1 : &dnssd->features2;
    uint32_t mask = 1u << (bit % 32);
    *features = val ? (*features | mask) : (*features & ~mask);
}

uint64_t dnssd_get_airplay_features(dnssd_t *dnssd) {
    return ((uint64_t) dnssd->features2 << 32) | dnssd->features1;
}

/* --- Android-specific accessors for JNI layer --- */

int android_dnssd_get_raop_txt_count(dnssd_t *dnssd) {
    return dnssd->raop_record.count;
}

const char *android_dnssd_get_raop_txt_key(dnssd_t *dnssd, int index) {
    txt_record_t *rec = &dnssd->raop_record;
    if (index < 0 || index >= rec->count) return NULL;
    return rec->entries[index].key;
}

const char *android_dnssd_get_raop_txt_val(dnssd_t *dnssd, int index) {
    txt_record_t *rec = &dnssd->raop_record;
    if (index < 0 || index >= rec->count) return NULL;
    return rec->entries[index].val;
}

int android_dnssd_get_airplay_txt_count(dnssd_t *dnssd) {
    return dnssd->airplay_record.count;
}

const char *android_dnssd_get_airplay_txt_key(dnssd_t *dnssd, int index) {
    txt_record_t *rec = &dnssd->airplay_record;
    if (index < 0 || index >= rec->count) return NULL;
    return rec->entries[index].key;
}

const char *android_dnssd_get_airplay_txt_val(dnssd_t *dnssd, int index) {
    txt_record_t *rec = &dnssd->airplay_record;
    if (index < 0 || index >= rec->count) return NULL;
    return rec->entries[index].val;
}

void android_dnssd_set_codecs(dnssd_t *dnssd, int alac, int aac) {
    /* Build cn string: 0=PCM (always), 1=ALAC, 2=AAC, 3=AAC-ELD */
    char buf[16];
    int pos = 0;
    pos += snprintf(buf + pos, sizeof(buf) - pos, "0");
    if (alac) pos += snprintf(buf + pos, sizeof(buf) - pos, ",1");
    if (aac) pos += snprintf(buf + pos, sizeof(buf) - pos, ",2,3");
    strncpy(dnssd->codec_cn, buf, sizeof(dnssd->codec_cn) - 1);
}

void android_dnssd_set_model(dnssd_t *dnssd, const char *model) {
    if (!dnssd || !model || !model[0]) return;
    strncpy(dnssd->model, model, sizeof(dnssd->model) - 1);
    dnssd->model[sizeof(dnssd->model) - 1] = '\0';
}

void android_dnssd_set_homekit(dnssd_t *dnssd, int enabled,
                               const char *pairing_id,
                               const char *manufacturer,
                               const char *serial,
                               const char *firmware) {
    if (!dnssd) return;
    dnssd->homekit_enabled = enabled ? 1 : 0;
    if (pairing_id) {
        strncpy(dnssd->hk_pi, pairing_id, sizeof(dnssd->hk_pi) - 1);
        dnssd->hk_pi[sizeof(dnssd->hk_pi) - 1] = '\0';
    }
    if (manufacturer) {
        strncpy(dnssd->hk_manufacturer, manufacturer, sizeof(dnssd->hk_manufacturer) - 1);
        dnssd->hk_manufacturer[sizeof(dnssd->hk_manufacturer) - 1] = '\0';
    }
    if (serial) {
        strncpy(dnssd->hk_serial, serial, sizeof(dnssd->hk_serial) - 1);
        dnssd->hk_serial[sizeof(dnssd->hk_serial) - 1] = '\0';
    }
    if (firmware) {
        strncpy(dnssd->hk_firmware, firmware, sizeof(dnssd->hk_firmware) - 1);
        dnssd->hk_firmware[sizeof(dnssd->hk_firmware) - 1] = '\0';
    }
}

const char *android_dnssd_get_raop_servname(dnssd_t *dnssd) {
    return dnssd->raop_servname;
}
