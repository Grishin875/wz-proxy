#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <map>
#include <utility>
#include <optional>
#include <memory>
#include <openssl/evp.h>

namespace tgproxy {

// Telegram IP ranges
extern const std::vector<std::pair<uint32_t, uint32_t>> TG_IP_RANGES;

// IP to DC mapping
extern const std::map<std::string, std::pair<int, bool>> IP_TO_DC;

// Check if IP is in Telegram ranges
bool is_telegram_ip(const std::string& ip);

// Extract DC ID from MTProto init packet (64 bytes)
// Returns (dc_id, is_media)
std::pair<std::optional<int>, bool> extract_dc_from_init(const std::vector<uint8_t>& data);

// Patch DC ID in init packet
std::vector<uint8_t> patch_init_dc(const std::vector<uint8_t>& data, int dc);

// Get WebSocket domains for DC
std::vector<std::string> get_ws_domains(int dc, bool is_media);

// Message splitter for MTProto abridged protocol
class MsgSplitter {
public:
    MsgSplitter(const std::vector<uint8_t>& init_data);
    std::vector<std::vector<uint8_t>> split(const std::vector<uint8_t>& chunk);

private:
    struct EvpCtxDeleter {
        void operator()(EVP_CIPHER_CTX* ctx) const { EVP_CIPHER_CTX_free(ctx); }
    };

    std::vector<uint8_t> key_;
    std::vector<uint8_t> iv_;
    std::unique_ptr<EVP_CIPHER_CTX, EvpCtxDeleter> cipher_ctx_;
};

} // namespace tgproxy
