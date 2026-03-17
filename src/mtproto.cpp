#include "mtproto.h"
#include "logger.h"
#include <openssl/aes.h>
#include <openssl/evp.h>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace tgproxy {

const std::vector<std::pair<uint32_t, uint32_t>> TG_IP_RANGES = {
    {0xB94C9700, 0xB94C97FF}, // 185.76.151.0/24
    {0x959AA000, 0x959AAFFF}, // 149.154.160.0/20
    {0x5B69C000, 0x5B69C1FF}, // 91.105.192.0/23
    {0x5B6C0000, 0x5B6CFFFF}, // 91.108.0.0/16
};

const std::map<std::string, std::pair<int, bool>> IP_TO_DC = {
    // DC1
    {"149.154.175.50", {1, false}}, {"149.154.175.51", {1, false}},
    {"149.154.175.53", {1, false}}, {"149.154.175.54", {1, false}},
    {"149.154.175.52", {1, true}},
    // DC2
    {"149.154.167.41", {2, false}}, {"149.154.167.50", {2, false}},
    {"149.154.167.51", {2, false}}, {"149.154.167.220", {2, false}},
    {"95.161.76.100", {2, false}},
    {"149.154.167.151", {2, true}}, {"149.154.167.222", {2, true}},
    {"149.154.167.223", {2, true}}, {"149.154.162.123", {2, true}},
    // DC3
    {"149.154.175.100", {3, false}}, {"149.154.175.101", {3, false}},
    {"149.154.175.102", {3, true}},
    // DC4
    {"149.154.167.91", {4, false}}, {"149.154.167.92", {4, false}},
    {"149.154.164.250", {4, true}}, {"149.154.166.120", {4, true}},
    {"149.154.166.121", {4, true}}, {"149.154.167.118", {4, true}},
    {"149.154.165.111", {4, true}},
    // DC5
    {"91.108.56.100", {5, false}}, {"91.108.56.101", {5, false}},
    {"91.108.56.116", {5, false}}, {"91.108.56.126", {5, false}},
    {"149.154.171.5", {5, false}},
    {"91.108.56.102", {5, true}}, {"91.108.56.128", {5, true}},
    {"91.108.56.151", {5, true}},
};

bool is_telegram_ip(const std::string& ip) {
    struct in_addr addr;
    if (inet_pton(AF_INET, ip.c_str(), &addr) != 1) {
        return false;
    }
    uint32_t ip_num = ntohl(addr.s_addr);
    
    for (const auto& range : TG_IP_RANGES) {
        if (ip_num >= range.first && ip_num <= range.second) {
            return true;
        }
    }
    return false;
}

std::pair<std::optional<int>, bool> extract_dc_from_init(const std::vector<uint8_t>& data) {
    if (data.size() < 64) {
        return {std::nullopt, false};
    }
    
    try {
        std::vector<uint8_t> key(data.begin() + 8, data.begin() + 40);
        std::vector<uint8_t> iv(data.begin() + 40, data.begin() + 56);
        
        auto ctx_del = [](EVP_CIPHER_CTX* c){ EVP_CIPHER_CTX_free(c); };
        std::unique_ptr<EVP_CIPHER_CTX, decltype(ctx_del)> ctx(EVP_CIPHER_CTX_new(), ctx_del);
        if (!ctx) return {std::nullopt, false};
        
        EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_ctr(), nullptr, key.data(), iv.data());
        
        std::vector<uint8_t> keystream(64, 0);
        int len;
        EVP_EncryptUpdate(ctx.get(), keystream.data(), &len, keystream.data(), 64);
        
        std::vector<uint8_t> plain(8);
        for (int i = 0; i < 8; ++i) {
            plain[i] = data[56 + i] ^ keystream[56 + i];
        }
        
        uint32_t proto = *reinterpret_cast<const uint32_t*>(plain.data());
        int16_t dc_raw = *reinterpret_cast<const int16_t*>(plain.data() + 4);
        
        Logger::debug("DC extraction: proto=0x%08X dc_raw=%d", proto, dc_raw);
        
        if (proto == 0xEFEFEFEF || proto == 0xEEEEEEEE || proto == 0xDDDDDDDD) {
            int dc = std::abs(dc_raw);
            if (dc >= 1 && dc <= 5) {
                return {dc, dc_raw < 0};
            }
        }
    } catch (...) {
        Logger::debug("DC extraction failed");
    }
    
    return {std::nullopt, false};
}

std::vector<uint8_t> patch_init_dc(const std::vector<uint8_t>& data, int dc) {
    if (data.size() < 64) return data;
    
    int16_t new_dc = static_cast<int16_t>(dc);
    
    try {
        std::vector<uint8_t> key(data.begin() + 8, data.begin() + 40);
        std::vector<uint8_t> iv(data.begin() + 40, data.begin() + 56);
        
        auto ctx_del = [](EVP_CIPHER_CTX* c){ EVP_CIPHER_CTX_free(c); };
        std::unique_ptr<EVP_CIPHER_CTX, decltype(ctx_del)> ctx(EVP_CIPHER_CTX_new(), ctx_del);
        if (!ctx) return data;
        
        EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_ctr(), nullptr, key.data(), iv.data());
        
        std::vector<uint8_t> keystream(64, 0);
        int len;
        EVP_EncryptUpdate(ctx.get(), keystream.data(), &len, keystream.data(), 64);
        
        std::vector<uint8_t> patched(data.begin(), data.begin() + 64);
        uint8_t* dc_bytes = reinterpret_cast<uint8_t*>(&new_dc);
        patched[60] = keystream[60] ^ dc_bytes[0];
        patched[61] = keystream[61] ^ dc_bytes[1];
        
        Logger::debug("Init patched: dc_id -> %d", dc);
        if (data.size() > 64)
            patched.insert(patched.end(), data.begin() + 64, data.end());
        return patched;
    } catch (...) {
        return data;
    }
}

std::vector<std::string> get_ws_domains(int dc, bool is_media) {
    std::string n = std::to_string(dc);
    if (is_media) {
        return {"kws" + n + "-1.web.telegram.org",
                "kws" + n + ".web.telegram.org"};
    }
    return {"kws" + n + ".web.telegram.org",
            "kws" + n + "-1.web.telegram.org"};
}

MsgSplitter::MsgSplitter(const std::vector<uint8_t>& init_data) {
    if (init_data.size() < 56) {
        throw std::runtime_error("Invalid init data");
    }
    
    key_ = std::vector<uint8_t>(init_data.begin() + 8, init_data.begin() + 40);
    iv_ = std::vector<uint8_t>(init_data.begin() + 40, init_data.begin() + 56);
    
    cipher_ctx_.reset(EVP_CIPHER_CTX_new());
    if (!cipher_ctx_) throw std::runtime_error("EVP_CIPHER_CTX_new failed");

    EVP_EncryptInit_ex(cipher_ctx_.get(), 
                       EVP_aes_256_ctr(), nullptr, key_.data(), iv_.data());
    
    // Skip init packet
    std::vector<uint8_t> dummy(64, 0);
    int len;
    EVP_EncryptUpdate(cipher_ctx_.get(), 
                      dummy.data(), &len, dummy.data(), 64);
}

std::vector<std::vector<uint8_t>> MsgSplitter::split(const std::vector<uint8_t>& chunk) {
    if (!cipher_ctx_) {
        return {chunk};
    }
    
    std::vector<uint8_t> plain(chunk.size());
    int len;
    EVP_EncryptUpdate(cipher_ctx_.get(),
                      plain.data(), &len, chunk.data(), chunk.size());
    
    std::vector<size_t> boundaries;
    size_t pos = 0;
    
    while (pos < plain.size()) {
        uint8_t first = plain[pos];
        size_t msg_len;
        
        if (first == 0x7f) {
            if (pos + 4 > plain.size()) break;
            msg_len = (*reinterpret_cast<const uint32_t*>(plain.data() + pos + 1) & 0xFFFFFF) * 4;
            pos += 4;
        } else {
            msg_len = first * 4;
            pos += 1;
        }
        
        if (msg_len == 0 || pos + msg_len > plain.size()) break;
        pos += msg_len;
        boundaries.push_back(pos);
    }
    
    if (boundaries.size() <= 1) {
        return {chunk};
    }
    
    std::vector<std::vector<uint8_t>> parts;
    size_t prev = 0;
    for (size_t b : boundaries) {
        parts.push_back(std::vector<uint8_t>(chunk.begin() + prev, chunk.begin() + b));
        prev = b;
    }
    if (prev < chunk.size()) {
        parts.push_back(std::vector<uint8_t>(chunk.begin() + prev, chunk.end()));
    }
    
    return parts;
}

} // namespace tgproxy
