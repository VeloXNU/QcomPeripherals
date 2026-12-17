#pragma once
struct assoc_parameters {
  uint32_t ssid_length; uint8_t ssid[32]; uint8_t bssid[6], unused[2];
  uint32_t key_version, key_length, key_cipher; uint16_t key_flags, key_index; uint8_t key[64];
};
// The layout defines the required prefix. New tail fields are opaque.
// Match the public network identity before reading any key metadata.
enum class AuthLayout : unsigned { narrow=12, wide=16 };
constexpr size_t associationPrefixBytes = sizeof(assoc_parameters) + unsigned(AuthLayout::wide);
enum class AssocError { ok, truncated, version, noMatch, ambiguous, invalidKey };
struct AssociationDecode {
    AssocError error;
    AuthLayout layout;
};
template<class Match>
AssociationDecode decodeAssociation(const void *src, size_t size, assoc_parameters &dst, Match match)
{
    const auto fail=[](AssocError error) { return AssociationDecode{error,AuthLayout::narrow}; };
    if (!src || size < 12 + sizeof(dst)) return fail(AssocError::truncated);
    const auto *p=static_cast<const uint8_t *>(src);
    uint32_t version;
    memcpy(&version,p,sizeof version);
    if (version!=1) return fail(AssocError::version);
    unsigned selected=0;
    bool secured=false;
    constexpr AuthLayout layouts[]={AuthLayout::narrow,AuthLayout::wide};
    for (auto layout:layouts) {
        unsigned offset=unsigned(layout);
        if (size < offset+sizeof(dst)) continue;
        const auto *net=p+offset;
        uint32_t n;
        memcpy(&n,net,sizeof n);
        if (!n || n>sizeof(dst.ssid)) continue;
        bool privacy=false;
        if (!match(net+__builtin_offsetof(assoc_parameters,ssid),n,
                   net+__builtin_offsetof(assoc_parameters,bssid),privacy)) continue;
        if (selected) return fail(AssocError::ambiguous);
        selected=offset;
        secured=privacy;
    }
    if (!selected) return fail(AssocError::noMatch);
    uint32_t len;
    memcpy(&len,p+selected+__builtin_offsetof(assoc_parameters,key_length),sizeof len);
    if (len>sizeof(dst.key) || (secured ? len<8 : len!=0)) return fail(AssocError::invalidKey);
    memcpy(&dst,p+selected,sizeof dst);
    return {AssocError::ok,AuthLayout(selected)};
}
