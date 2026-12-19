#include "securechannel.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>

#include <openssl/err.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Network
{
    namespace
    {
        using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
        using Context = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>;
        using Fingerprint = std::array<unsigned char, 32>;
        using Token = std::array<unsigned char, uuidSize>;
        constexpr std::size_t maxFrame = 512 * 1024;

        void check(bool ok)
        {
            if (!ok)
                throw SecurityError("Could not establish a secure Project Numidium connection");
        }

        template <std::size_t N>
        std::array<unsigned char, N> randomBytes()
        {
            std::array<unsigned char, N> bytes;
            check(RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) == 1);
            return bytes;
        }

        Key makeKey(const Fingerprint& seed)
        {
            Key key(EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, seed.data(), seed.size()), EVP_PKEY_free);
            check(key != nullptr);
            return key;
        }

        Key clientKey(const std::filesystem::path& profile)
        {
            if (profile.empty())
                throw SecurityError("A profile directory is required for remote play");
            std::filesystem::create_directories(profile);
            const auto path = profile / "multiplayer-account.key";
            Fingerprint seed;
            if (!std::filesystem::exists(path))
            {
                seed = randomBytes<32>();
                // Exclusive creation prevents a second game process from replacing the account.
#ifdef _WIN32
                std::FILE* output = nullptr;
                _wfopen_s(&output, path.c_str(), L"wbx");
#else
                const int fd = ::open(path.c_str(), O_CREAT | O_WRONLY | O_EXCL, 0600);
                std::FILE* output = fd < 0 ? nullptr : ::fdopen(fd, "wb");
                if (!output && fd >= 0)
                    ::close(fd);
#endif
                if (output)
                {
                    const auto count = std::fwrite(seed.data(), 1, seed.size(), output);
                    if (std::fclose(output) != 0 || count != seed.size())
                        throw SecurityError("Could not save multiplayer-account.key");
                }
            }
            std::ifstream input(path, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(seed.data()), seed.size()) || input.peek() != EOF)
                throw SecurityError("Cannot read multiplayer-account.key. Restore the original key to recover characters.");
            auto key = makeKey(seed);
            OPENSSL_cleanse(seed.data(), seed.size());
            return key;
        }

        bool fingerprint(X509* cert, Fingerprint& result)
        {
            unsigned int size = 0;
            return cert && X509_pubkey_digest(cert, EVP_sha256(), result.data(), &size) == 1 && size == result.size();
        }

        // We use self-signed public keys. TLS CertificateVerify proves possession. The invite pins the
        // server key before the client sends its own certificate. Client keys identify accounts directly.
        int verifyKey(X509_STORE_CTX* store, void* expected)
        {
            auto* cert = X509_STORE_CTX_get0_cert(store);
            auto* key = cert ? X509_get0_pubkey(cert) : nullptr;
            Fingerprint digest;
            if (!key || EVP_PKEY_base_id(key) != EVP_PKEY_ED25519 || X509_verify(cert, key) != 1
                || !fingerprint(cert, digest) || (expected && CRYPTO_memcmp(expected, digest.data(), digest.size()) != 0))
            {
                X509_STORE_CTX_set_error(store, X509_V_ERR_CERT_REJECTED);
                return 0;
            }
            X509_STORE_CTX_set_error(store, X509_V_OK);
            return 1;
        }

        Context makeContext(const Key& key, Fingerprint* expectedServer)
        {
            Context ctx(SSL_CTX_new(TLS_method()), SSL_CTX_free);
            check(ctx && SSL_CTX_set_min_proto_version(ctx.get(), TLS1_3_VERSION) == 1);
            SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, nullptr);
            SSL_CTX_set_cert_verify_callback(ctx.get(), verifyKey, expectedServer ? expectedServer->data() : nullptr);
            SSL_CTX_set_session_cache_mode(ctx.get(), SSL_SESS_CACHE_OFF);
            SSL_CTX_set_num_tickets(ctx.get(), 0);
            SSL_CTX_set_max_cert_list(ctx.get(), 8192);

            std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
            check(cert && X509_set_version(cert.get(), 2) == 1 && ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1));
            auto* subject = X509_get_subject_name(cert.get());
            check(X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
                      reinterpret_cast<const unsigned char*>("Numidium"), -1, -1, 0) == 1);
            check(X509_set_issuer_name(cert.get(), subject) == 1 && X509_set_pubkey(cert.get(), key.get()) == 1);
            check(X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0)
                && X509_gmtime_adj(X509_getm_notAfter(cert.get()), 365 * 24 * 3600));
            check(X509_sign(cert.get(), key.get(), nullptr) > 0);
            check(SSL_CTX_use_certificate(ctx.get(), cert.get()) == 1 && SSL_CTX_use_PrivateKey(ctx.get(), key.get()) == 1);
            return ctx;
        }

        constexpr std::string_view hex = "0123456789abcdef";

        void decode(std::string_view& input, std::span<unsigned char> bytes)
        {
            for (auto& byte : bytes)
            {
                const auto high = hex.find(input[0]);
                const auto low = hex.find(input[1]);
                if (high == hex.npos || low == hex.npos)
                    throw SecurityError("Invalid invite code");
                byte = static_cast<unsigned char>((high << 4) | low);
                input.remove_prefix(2);
            }
        }
    }

    struct ListenerCredentials::Impl
    {
        Context mContext = makeContext(makeKey(randomBytes<32>()), nullptr);
        Token mToken = randomBytes<uuidSize>();
    };

    ListenerCredentials::ListenerCredentials()
        : mImpl(std::make_shared<Impl>())
    {
    }

    std::string ListenerCredentials::inviteCode() const
    {
        Fingerprint pin;
        check(fingerprint(SSL_CTX_get0_certificate(mImpl->mContext.get()), pin));
        std::string result;
        const auto append = [&](auto bytes) {
            for (const auto byte : bytes)
            {
                result += hex[byte >> 4];
                result += hex[byte & 15];
            }
        };
        append(pin);
        append(mImpl->mToken);
        return result;
    }

    struct SecureChannel::Impl
    {
        Fingerprint mPin{};
        Token mToken{};
        std::unique_ptr<SSL, decltype(&SSL_free)> mTls{ nullptr, SSL_free };

        void initialize(SSL_CTX* context, bool server)
        {
            mTls.reset(SSL_new(context));
            check(mTls != nullptr);
            SSL_set0_rbio(mTls.get(), BIO_new(BIO_s_mem()));
            SSL_set0_wbio(mTls.get(), BIO_new(BIO_s_mem()));
            check(SSL_get_rbio(mTls.get()) && SSL_get_wbio(mTls.get()));
            if (server)
                SSL_set_accept_state(mTls.get());
            else
                SSL_set_connect_state(mTls.get());
        }
    };

    SecureChannel::SecureChannel(const ListenerCredentials& listener)
        : mImpl(std::make_unique<Impl>())
    {
        mImpl->mToken = listener.mImpl->mToken;
        mImpl->initialize(listener.mImpl->mContext.get(), true);
    }

    SecureChannel::SecureChannel(const std::filesystem::path& profile, std::string_view invite)
        : mImpl(std::make_unique<Impl>())
    {
        if (invite.size() != 2 * (mImpl->mPin.size() + mImpl->mToken.size()))
            throw SecurityError("Expected a 96-character server invite code");
        decode(invite, mImpl->mPin);
        decode(invite, mImpl->mToken);
        const auto context = makeContext(clientKey(profile), &mImpl->mPin);
        mImpl->initialize(context.get(), false);
    }

    SecureChannel::~SecureChannel() = default;

    bool SecureChannel::ready() const
    {
        return SSL_is_init_finished(mImpl->mTls.get()) == 1;
    }

    void SecureChannel::start()
    {
        auto* tls = mImpl->mTls.get();
        ERR_clear_error();
        const int result = SSL_do_handshake(tls);
        if (result != 1 && SSL_get_error(tls, result) != SSL_ERROR_WANT_READ)
            throw SecurityError("TLS authentication failed. Check the server invite code.");
    }

    std::vector<std::uint8_t> SecureChannel::receive(std::span<const std::uint8_t> packet)
    {
        auto* tls = mImpl->mTls.get();
        check(!packet.empty() && packet.size() <= maxFrame);
        check(BIO_write(SSL_get_rbio(tls), packet.data(), static_cast<int>(packet.size())) == int(packet.size()));
        if (!ready())
            start();

        // One reliable GNS message contains the complete output of one TLS write, possibly several records.
        std::vector<std::uint8_t> data;
        std::array<std::uint8_t, 16384> buffer;
        while (ready())
        {
            ERR_clear_error();
            const int count = SSL_read(tls, buffer.data(), static_cast<int>(buffer.size()));
            if (count <= 0)
            {
                check(SSL_get_error(tls, count) == SSL_ERROR_WANT_READ);
                break;
            }
            check(data.size() + count <= maxFrame);
            data.insert(data.end(), buffer.begin(), buffer.begin() + count);
        }
        return data;
    }

    void SecureChannel::write(std::span<const std::uint8_t> packet)
    {
        check(ready() && !packet.empty() && packet.size() <= maxFrame);
        check(SSL_write(mImpl->mTls.get(), packet.data(), static_cast<int>(packet.size())) == int(packet.size()));
    }

    std::vector<std::uint8_t> SecureChannel::takeOutput()
    {
        auto* output = SSL_get_wbio(mImpl->mTls.get());
        std::vector<std::uint8_t> bytes(BIO_ctrl_pending(output));
        if (!bytes.empty())
            check(BIO_read(output, bytes.data(), static_cast<int>(bytes.size())) == int(bytes.size()));
        return bytes;
    }

    Hello SecureChannel::clientHello(Hello hello) const
    {
        check(ready());
        std::ranges::copy(mImpl->mToken, hello.begin() + accountOffset);
        return hello;
    }

    std::optional<AccountId> SecureChannel::authenticate(std::span<const std::uint8_t> token) const
    {
        if (!ready() || token.size() != uuidSize || CRYPTO_memcmp(token.data(), mImpl->mToken.data(), uuidSize) != 0)
            return {};
        auto* tls = mImpl->mTls.get();
        Fingerprint digest;
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
        check(fingerprint(SSL_get0_peer_certificate(tls), digest));
#else
        std::unique_ptr<X509, decltype(&X509_free)> peer(SSL_get_peer_certificate(tls), X509_free);
        check(fingerprint(peer.get(), digest));
#endif
        digest[6] = (digest[6] & 0x0f) | 0x80;
        digest[8] = (digest[8] & 0x3f) | 0x80;
        return AccountId::fromBytes(std::span(digest).first(uuidSize));
    }
}
