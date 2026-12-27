#define WIN32_LEAN_AND_MEAN
#pragma warning(push)
#pragma warning(disable: 4191)
#pragma warning(disable : 4996)

#include <Requests.h>
#include "../IBaseApi.h"
#include "../Ark/ArkBaseApi.h"
#include "../ApiConfig.h"
#include "../Commands.h"
#include "../CrashDiagnostics.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <exception>
#include <fstream>
#include <intrin.h>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <variant>
#include <wincrypt.h>

// The API headers above turn C4191 back on (UE compiler setup); OpenSSL and Poco cast generic function
// pointers on purpose
#pragma warning(disable : 4191)

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include "json.hpp"

#include "Poco/StreamCopier.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/SharedPtr.h"
#include "Poco/String.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/NetSSL.h"
#include <Poco/Net/InvalidCertificateHandler.h>
#include <Poco/Net/RejectCertificateHandler.h>
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include <Poco/Path.h>
#include <Poco/NullStream.h>
#include <Poco/Net/NetException.h>
#include "Poco/Net/Context.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Timespan.h"

namespace API
{
	namespace {
		constexpr std::size_t MaxUtilityRedirects = 5;

		struct CertificateStoreCloser
		{
			void operator()(void* store) const noexcept { CertCloseStore(store, 0); }
		};

		struct X509Freer
		{
			void operator()(X509* certificate) const noexcept { X509_free(certificate); }
		};

		void AddWindowsRootStoreToContext(SSL_CTX* sslContext, DWORD storeLocation)
		{
			const std::unique_ptr<void, CertificateStoreCloser> certificateStore(CertOpenStore(
				CERT_STORE_PROV_SYSTEM_W,
				0,
				0,
				storeLocation | CERT_STORE_OPEN_EXISTING_FLAG | CERT_STORE_READONLY_FLAG,
				L"ROOT"));
			if (!certificateStore)
				return;

			X509_STORE* opensslStore = SSL_CTX_get_cert_store(sslContext);
			// Each call frees the certificate it is given, and the last one returns nullptr
			PCCERT_CONTEXT certificate = nullptr;
			while ((certificate = CertEnumCertificatesInStore(certificateStore.get(), certificate)) != nullptr)
			{
				const unsigned char* encodedCertificate = certificate->pbCertEncoded;
				const std::unique_ptr<X509, X509Freer> opensslCertificate(d2i_X509(
					nullptr, &encodedCertificate, static_cast<long>(certificate->cbCertEncoded)));
				if (!opensslCertificate)
				{
					ERR_clear_error();
					continue;
				}

				if (X509_STORE_add_cert(opensslStore, opensslCertificate.get()) != 1)
					ERR_clear_error(); // Duplicate roots are expected across Windows stores.
			}
		}

		void LoadWindowsTrustedRoots(SSL_CTX* sslContext)
		{
			AddWindowsRootStoreToContext(sslContext, CERT_SYSTEM_STORE_LOCAL_MACHINE);
			AddWindowsRootStoreToContext(sslContext, CERT_SYSTEM_STORE_CURRENT_USER);
		}

		struct CertificateFreer
		{
			void operator()(const CERT_CONTEXT* certificate) const noexcept { CertFreeCertificateContext(certificate); }
		};

		struct CertificateChainFreer
		{
			void operator()(const CERT_CHAIN_CONTEXT* chain) const noexcept { CertFreeCertificateChain(chain); }
		};

		using WindowsCertificate = std::unique_ptr<const CERT_CONTEXT, CertificateFreer>;

		// Copies an OpenSSL certificate into a Windows certificate store; empty on failure
		WindowsCertificate AddToStore(HCERTSTORE store, X509* certificate)
		{
			unsigned char* encoded = nullptr;
			const int size = i2d_X509(certificate, &encoded);
			if (size <= 0)
			{
				ERR_clear_error();
				return {};
			}

			PCCERT_CONTEXT added = nullptr;
			if (!CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, encoded, static_cast<DWORD>(size),
				CERT_STORE_ADD_ALWAYS, &added))
				added = nullptr;
			OPENSSL_free(encoded);
			return WindowsCertificate(added);
		}

		int ToVerifyError(DWORD status)
		{
			if (status == CERT_TRUST_NO_ERROR)
				return X509_V_OK;
			if (status & CERT_TRUST_IS_NOT_SIGNATURE_VALID)
				return X509_V_ERR_CERT_SIGNATURE_FAILURE;
			if (status & CERT_TRUST_IS_UNTRUSTED_ROOT)
				return X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN;
			if (status & CERT_TRUST_IS_PARTIAL_CHAIN)
				return X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY;
			if (status & CERT_TRUST_IS_NOT_TIME_VALID)
				return X509_V_ERR_CERT_HAS_EXPIRED;
			if (status & CERT_TRUST_IS_NOT_VALID_FOR_USAGE)
				return X509_V_ERR_INVALID_PURPOSE;
			return X509_V_ERR_CERT_UNTRUSTED;
		}

		int CheckChainWithWindows(X509_STORE_CTX* context)
		{
			X509* serverCertificate = X509_STORE_CTX_get0_cert(context);
			const std::unique_ptr<void, CertificateStoreCloser> store(
				CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr));
			if (serverCertificate == nullptr || !store)
				return X509_V_ERR_UNSPECIFIED;

			// The other certificates the server sent, for Windows to build the chain with
			const STACK_OF(X509)* sent = X509_STORE_CTX_get0_untrusted(context);
			for (int i = 0; i < sk_X509_num(sent); ++i)
				AddToStore(store.get(), sk_X509_value(sent, i));

			const WindowsCertificate certificate = AddToStore(store.get(), serverCertificate);
			if (!certificate)
				return X509_V_ERR_UNSPECIFIED;

			LPSTR serverUsage = const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH);
			CERT_CHAIN_PARA parameters{};
			parameters.cbSize = sizeof(parameters);
			parameters.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
			parameters.RequestedUsage.Usage.cUsageIdentifier = 1;
			parameters.RequestedUsage.Usage.rgpszUsageIdentifier = &serverUsage;

			PCCERT_CHAIN_CONTEXT built = nullptr;
			if (!CertGetCertificateChain(nullptr, certificate.get(), nullptr, store.get(), &parameters, 0, nullptr, &built))
				return X509_V_ERR_UNSPECIFIED;
			const std::unique_ptr<const CERT_CHAIN_CONTEXT, CertificateChainFreer> chain(built);
			return ToVerifyError(chain->TrustStatus.dwErrorStatus);
		}

		// OpenSSL's own chain check first. If it fails, Windows checks the chain and decides: it downloads many
		// root certificates when they are first needed, and OpenSSL knows just the installed ones. Windows refuses
		// expired and untrusted certificates itself. Poco checks the host name afterwards.
		int VerifyCertificateChain(X509_STORE_CTX* context, void*)
		{
			if (X509_verify_cert(context) == 1)
				return 1;

			const int error = CheckChainWithWindows(context);
			X509_STORE_CTX_set_error(context, error);
			if (error == X509_V_OK)
			{
				ERR_clear_error();
				return 1;
			}

			// The exception only says "certificate verify failed". Repeats of the same reason are not logged.
			static std::atomic<int> lastLogged{ X509_V_OK };
			if (lastLogged.exchange(error) != error)
			{
				const auto* ssl = static_cast<const SSL*>(
					X509_STORE_CTX_get_ex_data(context, SSL_get_ex_data_X509_STORE_CTX_idx()));
				const char* host = ssl != nullptr ? SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name) : nullptr;
				Log::GetLog()->warn("HTTPS certificate of {} refused: {}", host != nullptr ? host : "the server",
					X509_verify_cert_error_string(error));
			}
			return 0;
		}

		class SSLRuntime final
		{
		public:
			SSLRuntime()
			{
				Poco::Net::initializeSSL();
			}

			~SSLRuntime()
			{
				Poco::Net::uninitializeSSL();
			}

			SSLRuntime(const SSLRuntime&) = delete;
			SSLRuntime& operator=(const SSLRuntime&) = delete;
		};

		class VerifiedTLSContext final
		{
		public:
			VerifiedTLSContext()
			{
				Poco::Net::Context::Params params;
				params.verificationMode = Poco::Net::Context::VERIFY_STRICT;
				params.loadDefaultCAs = false;

				context_ = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, params);
				LoadWindowsTrustedRoots(context_->sslContext());
				Poco::SharedPtr<Poco::Net::InvalidCertificateHandler> certificateHandler =
					new Poco::Net::RejectCertificateHandler(false);
				context_->setInvalidCertificateHandler(certificateHandler);
				SSL_CTX_set_cert_verify_callback(context_->sslContext(), VerifyCertificateChain, nullptr);
			}

			Poco::Net::Context::Ptr GetContext() const
			{
				return context_;
			}

			VerifiedTLSContext(const VerifiedTLSContext&) = delete;
			VerifiedTLSContext& operator=(const VerifiedTLSContext&) = delete;

		private:
			// Members are destroyed in reverse order, so the context is released before SSL is uninitialized.
			SSLRuntime sslRuntime_;
			Poco::Net::Context::Ptr context_;
		};

		Poco::Net::Context::Ptr GetVerifiedTLSContext()
		{
			static VerifiedTLSContext verifiedContext;
			return verifiedContext.GetContext();
		}

		bool IsHTTPS(const Poco::URI& uri)
		{
			return Poco::icompare(uri.getScheme(), "https") == 0;
		}

		bool IsSupportedHTTPURI(const Poco::URI& uri)
		{
			return !uri.getHost().empty()
				&& (IsHTTPS(uri) || Poco::icompare(uri.getScheme(), "http") == 0);
		}

		bool IsRedirectStatus(Poco::Net::HTTPResponse::HTTPStatus status)
		{
			return status == Poco::Net::HTTPResponse::HTTP_MOVED_PERMANENTLY
				|| status == Poco::Net::HTTPResponse::HTTP_FOUND
				|| status == Poco::Net::HTTPResponse::HTTP_SEE_OTHER
				|| status == Poco::Net::HTTPResponse::HTTP_TEMPORARY_REDIRECT
				|| status == Poco::Net::HTTPResponse::HTTP_PERMANENT_REDIRECT;
		}

		bool IsSameOrigin(const Poco::URI& lhs, const Poco::URI& rhs)
		{
			return Poco::icompare(lhs.getScheme(), rhs.getScheme()) == 0
				&& Poco::icompare(lhs.getHost(), rhs.getHost()) == 0
				&& lhs.getPort() == rhs.getPort();
		}

		bool IsSensitiveHeader(const std::string& name)
		{
			return Poco::icompare(name, "Authorization") == 0
				|| Poco::icompare(name, "Proxy-Authorization") == 0
				|| Poco::icompare(name, "Cookie") == 0
				|| Poco::icompare(name, "Cookie2") == 0
				|| Poco::icompare(name, "Host") == 0;
		}

		void AddRequestHeaders(Poco::Net::HTTPRequest& request, const std::vector<std::string>& headers,
			bool allowSensitiveHeaders)
		{
			for (const auto& header : headers)
			{
				const auto separator = header.find(':');
				if (separator == std::string::npos || separator == 0)
					continue;

				const std::string name = Poco::trim(header.substr(0, separator));
				if (name.empty() || (!allowSensitiveHeaders && IsSensitiveHeader(name)))
					continue;

				request.add(name, Poco::trim(header.substr(separator + 1)));
			}
		}

		std::unique_ptr<Poco::Net::HTTPClientSession> CreateUtilitySession(const Poco::URI& uri)
		{
			std::unique_ptr<Poco::Net::HTTPClientSession> session;
			if (IsHTTPS(uri))
			{
				session = std::make_unique<Poco::Net::HTTPSClientSession>(
					uri.getHost(), uri.getPort(), GetVerifiedTLSContext());
			}
			else
			{
				session = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
			}

			session->setConnectTimeout(Poco::Timespan(15, 0));
			session->setReceiveTimeout(Poco::Timespan(60, 0));
			session->setSendTimeout(Poco::Timespan(15, 0));
			return session;
		}

		std::string GetRequestTarget(const Poco::URI& uri)
		{
			const std::string target = uri.getPathAndQuery();
			return target.empty() ? "/" : target;
		}

		bool ResolveRedirect(const Poco::URI& currentUri, const std::string& location, Poco::URI& nextUri)
		{
			if (location.empty())
				return false;

			nextUri = currentUri;
			nextUri.resolve(location);

			if (!IsSupportedHTTPURI(nextUri))
				return false;

			// Never allow a secure request to be downgraded by a redirect.
			return !IsHTTPS(currentUri) || IsHTTPS(nextUri);
		}

		std::optional<HMODULE> TryGetModuleHandleFromAddress(void *address)
		{
			HMODULE HModule = nullptr;

			if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | 	GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)address, &HModule))
			{
				return HModule;
			}

			MEMORY_BASIC_INFORMATION mbi{};
			if (VirtualQuery(address, &mbi, sizeof(mbi)) == sizeof(mbi)
				&& mbi.State == MEM_COMMIT
				&& mbi.AllocationBase != nullptr)
			{
				return reinterpret_cast<HMODULE>(mbi.AllocationBase);
			}

			return std::nullopt;
		}

		std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)> DeprecatedCallbackAdapter(std::function<void(bool, std::string)> callback2Args)
		{
			auto callback3Args = [cb = std::move(callback2Args)](bool success, std::string result, std::unordered_map<std::string, std::string> /* Unused response headers */){
				cb(success, std::move(result));
			};

			return callback3Args;
		}

		bool IsHexDigit(char c)
		{
			return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
		}

		// already form encoded
		bool IsFormEncoded(const std::string& value)
		{
			constexpr std::string_view needs_encoding = "\"#<>\\^`{|}";

			bool encoded = false;
			for (size_t i = 0; i < value.size(); ++i)
			{
				const char c = value[i];
				if (c == '%')
				{
					if (i + 2 >= value.size() || !IsHexDigit(value[i + 1]) || !IsHexDigit(value[i + 2]))
					{
						return false;
					}

					encoded = true;
					i += 2;
				}
				else if (c == '+')
				{
					encoded = true;
				}
				else if (static_cast<unsigned char>(c) <= 0x20 || static_cast<unsigned char>(c) >= 0x7F
					|| needs_encoding.find(c) != std::string_view::npos)
				{
					return false;
				}
			}

			return encoded;
		}

		void AppendFormValue(const std::string& value, std::string& body)
		{
			// values may already be encoded
			if (IsFormEncoded(value))
			{
				body += value;
			}
			else
			{
				Poco::URI::encode(value, "!#$&'()*+,/:;=?@[]", body);
			}
		}

		using CallbackVariant = std::variant<std::function<void(bool, std::string)>, std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>>;
	}  // namespace

	class Requests::impl
	{
		public:
		uint64_t RegisterCallback(CallbackVariant callback, HMODULE callingPlugin);
		void EnqueueResult(std::string result, std::unordered_map<std::string, std::string> headers, uint64_t id, bool success);
		void EnqueueResult(std::string result, uint64_t id, bool success);
		void UnregisterCallbacksForModule(HMODULE pluginModule);

		bool LaunchGet(const std::string& url, const std::function<void(bool, std::string)>& callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule);
		bool LaunchPost(const std::string &url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)> &callback, const std::string &post_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule);
		bool LaunchPostForm(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback, const std::vector<std::string>& post_ids, const std::vector<std::string>& post_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule);
		bool LaunchPatch(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule);
		bool LaunchDelete(const std::string &url, const std::function<void(bool, std::string)> &callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule);

		Poco::Net::HTTPRequest ConstructRequest(const std::string& url, std::unique_ptr<Poco::Net::HTTPClientSession>& session, const std::vector<std::string>& headers, const std::string& request_type, long connectionTimeout, long receiveTimeout, long sendTimeout);
		std::string GetResponse(Poco::Net::HTTPClientSession& session, Poco::Net::HTTPResponse& response); std::unordered_map<std::string, std::string> GetResponseHeaders(Poco::Net::HTTPResponse& response);
		void LogRequestError(const std::string& url, const Poco::Exception& exc);
		void LogRequestError(const std::string& url, const char* what);

		void Update();

		// Request threads are pooled: an idle worker takes the next request, a new one starts only when all are
		// busy, and idle workers end after 30 seconds. max_threads_ > 0 caps the pool (MaxRequestThreads).
		using Task = std::function<void()>;
		bool Submit(Task task);
		void Shutdown();
		int max_threads_{0};
		bool verify_certificates_{false};

		private:
		void Worker(Task task);

		std::deque<Task> tasks_;
		int active_threads_{0};
		int idle_threads_{0};
		bool stopping_{false};
		std::mutex pool_mutex_;
		std::condition_variable wake_;

		struct RequestData {
			bool success;
			std::string result;
			std::unordered_map<std::string, std::string> headers = std::unordered_map<std::string, std::string>();
			uint64_t callbackId;
		};

		struct CallbackEntry {
			CallbackVariant callback;
			HMODULE pluginModule;
		};


		std::unordered_map<uint64_t, CallbackEntry> CallbacksMap_;
		std::vector<RequestData> RequestsVec_;
		std::mutex RequestMutex_;
		std::mutex CallbackMutex_;
		std::atomic<uint64_t> NextId_{1}; // 0 is an internal sentinel
	};

	// --- PIMPL ---

	Requests::Requests()
		: pimpl{ std::make_unique<impl>() }
	{
		// The shipped config.json has SuppressHttpErrors under "settings". The root is still
		// checked afterwards because that is the only place this used to be read from.
		const nlohmann::json& settings = AsaApi::Config::Settings();
		suppress_errors = settings.contains("SuppressHttpErrors")
			? AsaApi::Config::Value(settings, "SuppressHttpErrors", false)
			: AsaApi::Config::Value(AsaApi::Config::Root(), "SuppressHttpErrors", false);
		pimpl->max_threads_ = (std::max)(AsaApi::Config::Value(settings, "MaxRequestThreads", 0), 0);
		pimpl->verify_certificates_ = AsaApi::Config::Value(settings, "VerifyHttpsCertificates", false);

		Poco::Net::initializeSSL();
		Poco::SharedPtr<Poco::Net::InvalidCertificateHandler> ptrCert = new Poco::Net::RejectCertificateHandler(false);

		Poco::Net::Context::Ptr ptrContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", "", "", Poco::Net::Context::VERIFY_NONE, 9, false, "ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH");

		Poco::Net::SSLManager::instance().initializeClient(0, ptrCert, ptrContext);

		game_api->GetCommands()->AddOnTickCallback("RequestsUpdate", std::bind(&impl::Update, this->pimpl.get()));
	}

	Requests::~Requests()
	{
		pimpl->Shutdown();

		Poco::Net::uninitializeSSL();

		// Runs as a static destructor, after DllMain(DLL_PROCESS_DETACH) has already released game_api
		if (game_api)
			game_api->GetCommands()->RemoveOnTickCallback("RequestsUpdate");
	}

	Requests& Requests::Get()
	{
		static Requests instance;
		return instance;
	}

	void Requests::impl::LogRequestError(const std::string& url, const Poco::Exception& exc)
	{
		std::string host;
		try
		{
			host = Poco::URI(url).getHost();
		}
		catch (...)
		{
			host = "<unknown host>";
		}

		Log::GetLog()->error("HTTP request to '{}' failed: {}", host, exc.displayText());
	}

	// For anything that is not a Poco::Exception. Requests run on detached threads, where an
	// exception nobody catches ends in std::terminate and takes the server down.
	void Requests::impl::LogRequestError(const std::string& url, const char* what)
	{
		std::string host;
		try
		{
			host = Poco::URI(url).getHost();
		}
		catch (...)
		{
			host = "<unknown host>";
		}

		Log::GetLog()->error("HTTP request to '{}' failed: {}", host, what ? what : "unknown exception");
	}

	Poco::Net::HTTPRequest Requests::impl::ConstructRequest(const std::string& url, std::unique_ptr<Poco::Net::HTTPClientSession>& session,
		const std::vector<std::string>& headers, const std::string& request_type, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		Poco::URI uri(url);

		const std::string& path(uri.getPathAndQuery());

		if (uri.getScheme() == "https")
			session = verify_certificates_
				? std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), GetVerifiedTLSContext())
				: std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort());
		else
			session = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());

		if (connectionTimeout > 0L)
			session->setConnectTimeout(Poco::Timespan(connectionTimeout, 0L));
		if (receiveTimeout > 0L)
			session->setReceiveTimeout(Poco::Timespan(receiveTimeout, 0L));
		if (sendTimeout > 0L)
			session->setSendTimeout(Poco::Timespan(sendTimeout, 0L));

		Poco::Net::HTTPRequest request(request_type, path, Poco::Net::HTTPMessage::HTTP_1_1);

		if (!headers.empty())
		{
			for (const auto& header : headers)
			{
				const std::string& key = header.substr(0, header.find(":"));
				const std::string& data = header.substr(header.find(":") + 1);

				request.add(key, data);
			}
		}

		return request;
	}

	std::string Requests::impl::GetResponse(Poco::Net::HTTPClientSession& session, Poco::Net::HTTPResponse& response)
	{
		std::string response_body = "";
		std::istream& rs = session.receiveResponse(response);

		const int status = static_cast<int>(response.getStatus());
		const bool has_body = status >= 200 && status < 300 && status != Poco::Net::HTTPResponse::HTTP_NO_CONTENT;
		if (has_body)
		{
			std::ostringstream oss;
			Poco::StreamCopier::copyStream(rs, oss);
			response_body = oss.str();

			// The stream swallows a connection that drops or times out part-way and just ends early
			if (const Poco::Exception* error = session.networkException())
				error->rethrow();
			if (rs.bad() || (response.hasContentLength()
				&& response_body.size() != static_cast<std::uint64_t>(response.getContentLength64())))
				throw Poco::Net::MessageException("the connection closed before the whole response arrived");
		}
		else
		{
			Poco::NullOutputStream null;
			Poco::StreamCopier::copyStream(rs, null);
		}

		// A status with nothing to say, or a failure, is given as "<code> <reason>". A 200 stays exactly what was sent.
		if (!has_body || (response_body.empty() && status != Poco::Net::HTTPResponse::HTTP_OK))
			response_body = std::to_string(status) + " " + response.getReason();

		return response_body;
	}

	std::unordered_map<std::string, std::string> Requests::impl::GetResponseHeaders(Poco::Net::HTTPResponse& response)
	{
		std::unordered_map<std::string, std::string> headers;

		for (auto it = response.begin(); it != response.end(); ++it)
		{
			headers[it->first] = it->second;
		}

		return headers;
	}

	void Requests::impl::EnqueueResult(std::string result, uint64_t callbackId, bool success)
	{
		std::lock_guard<std::mutex> Guard(RequestMutex_);
		RequestsVec_.push_back({success, std::move(result), {}, callbackId});
	}

	void Requests::impl::EnqueueResult(std::string result, std::unordered_map<std::string, std::string> headers, uint64_t callbackId, bool success)
	{
		std::lock_guard<std::mutex> Guard(RequestMutex_);
		RequestsVec_.push_back({success, std::move(result), std::move(headers), callbackId});
	}

	uint64_t Requests::impl::RegisterCallback(CallbackVariant callback, HMODULE pluginModule)
	{
		std::lock_guard<std::mutex> Guard(CallbackMutex_);
		const uint64_t callbackId = NextId_.fetch_add(1);
		CallbacksMap_.emplace(callbackId, CallbackEntry{std::move(callback), pluginModule});
		return callbackId;
	}

    void Requests::impl::UnregisterCallbacksForModule(HMODULE pluginModule)
	{
		std::lock_guard<std::mutex> Guard(CallbackMutex_);
        size_t removed = std::erase_if(CallbacksMap_, [pluginModule](const auto& entry) {
			return entry.second.pluginModule == pluginModule;
        });

		if (removed > 0) {
			Log::GetLog()->debug("Drained {} pending HTTP request callbacks.", removed);
		}
	}

	void Requests::UnregisterCallbacksForModule(HMODULE pluginModule)
	{
		pimpl->UnregisterCallbacksForModule(pluginModule);
	}

    // --- GET REQUESTS ---

    bool Requests::impl::LaunchGet(const std::string& url, const std::function<void(bool, std::string)>& callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule)
	{
		const uint64_t callbackId = RegisterCallback(callback, pluginModule);

		const bool queued = Submit([this, url, headers, connectionTimeout, receiveTimeout, sendTimeout, suppressErrors, callbackId] {
			std::string Result = "";
			Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
			std::unique_ptr<Poco::Net::HTTPClientSession> session;
			bool completed = false;

			try {
				Poco::Net::HTTPRequest &&request =
					ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_GET, 	connectionTimeout, receiveTimeout, sendTimeout);

				session->sendRequest(request);
				Result = GetResponse(*session, response);
				completed = true;
			} catch (const Poco::Exception &exc) {
				if (!suppressErrors) LogRequestError(url, exc);
			}
			catch (const std::exception& exc)
			{
				if (!suppressErrors)
					LogRequestError(url, exc.what());
			}
			catch (...)
			{
				if (!suppressErrors)
					LogRequestError(url, "unknown exception");
			}

			const bool success = completed && (int)response.getStatus() >= 200 && (int)response.getStatus() < 300;

			EnqueueResult(std::move(Result), callbackId, success);
		});

		if (!queued)
			EnqueueResult(std::string(), callbackId, false);

		return true;
	}

	bool Requests::CreateGetRequest(const std::string& url, const std::function<void(bool, std::string)>& callback, std::vector<std::string> headers)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
		if (!HModuleOpt) {
			Log::GetLog()->error(
				"Failed to get module handle for caller of CreateGetRequest. Request cancelled. Error code: {}", GetLastError());
			return false;
		}

		return pimpl->LaunchGet(url, callback, headers, 0, 0, 0, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreateGetRequest(const std::string& url, const std::function<void(bool, std::string)>& callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
		if (!HModuleOpt) {
			Log::GetLog()->error(
				"Failed to get module handle for caller of CreateGetRequest. Request cancelled. Error code: {}", GetLastError());
			return false;
		}

		return pimpl->LaunchGet(url, callback, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	Requests::RequestSyncData Requests::CreateGetRequestSync(const std::string& url,
		std::vector<std::string> headers)
	{
		return CreateGetRequestSync(url, headers, 0L, 0L, 0L);
	}

	Requests::RequestSyncData Requests::CreateGetRequestSync(const std::string& url,
		std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		Requests::RequestSyncData Result;
		Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		std::unique_ptr<Poco::Net::HTTPClientSession> session;
		bool completed = false;

		try
		{
			Poco::Net::HTTPRequest&& request = pimpl->ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_GET, connectionTimeout, receiveTimeout, sendTimeout);

			session->sendRequest(request);
			Result.result = pimpl->GetResponse(*session, response);
			completed = true;
		}
		catch (const Poco::Exception& exc)
		{
			if (!suppress_errors)
				pimpl->LogRequestError(url, exc);
		}
		catch (const std::exception& exc)
		{
			if (!suppress_errors)
				pimpl->LogRequestError(url, exc.what());
		}
		catch (...)
		{
			if (!suppress_errors)
				pimpl->LogRequestError(url, "unknown exception");
		}

		Result.statusCode = (int)response.getStatus();
		Result.success = completed && (int)response.getStatus() >= 200
			&& (int)response.getStatus() < 300;


		return Result;
	}

	// --- POST REQUESTS ---

	bool Requests::impl::LaunchPost(const std::string &url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)> &callback, const std::string &post_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule)
	{
		const uint64_t callbackId = RegisterCallback(callback, pluginModule);

		const bool queued = Submit(
			[this, url, post_data, content_type, headers, connectionTimeout, receiveTimeout, sendTimeout, 	suppressErrors, callbackId] {
			std::string Result = "";
			std::unordered_map<std::string, std::string> responseHeaders;
			Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
			std::unique_ptr<Poco::Net::HTTPClientSession> session;
			bool completed = false;

			try {
				Poco::Net::HTTPRequest &&request =
					ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_POST, 	connectionTimeout, receiveTimeout, sendTimeout);

				request.setContentType(content_type);
				request.setContentLength(post_data.length());

				std::ostream & OutputStream = session->sendRequest(request);
				OutputStream << post_data;

				Result          = GetResponse(*session, response);
				responseHeaders = GetResponseHeaders(response);
				completed = true;
			} catch (const Poco::Exception &exc) {
				if (!suppressErrors) LogRequestError(url, exc);
			}
			catch (const std::exception& exc)
			{
				if (!suppressErrors)
					LogRequestError(url, exc.what());
			}
			catch (...)
			{
				if (!suppressErrors)
					LogRequestError(url, "unknown exception");
			}

			const bool success = completed && (int)response.getStatus() >= 200 && (int)response.getStatus() < 300;

			EnqueueResult(std::move(Result), std::move(responseHeaders), callbackId, success);
		});

		if (!queued)
			EnqueueResult(std::string(), callbackId, false);

		return true;
	}

	bool Requests::impl::LaunchPostForm(const std::string &url, const std::function<void(bool,std::string, std::unordered_map<std::string, std::string>)> &callback, const std::vector<std::string> &post_ids, const std::vector<std::string> &post_data,std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout,bool suppressErrors, HMODULE pluginModule)
	{
		const uint64_t callbackId = RegisterCallback(callback, pluginModule);

		const bool queued = Submit([this, url, post_ids, post_data, headers, connectionTimeout, receiveTimeout, sendTimeout, suppressErrors, callbackId] {
				std::string Result = "";
				std::unordered_map<std::string, std::string> responseHeaders;
				Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
				std::unique_ptr<Poco::Net::HTTPClientSession> session;
				bool completed = false;

				try
				{
					Poco::Net::HTTPRequest&& request = ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_POST, connectionTimeout, receiveTimeout, sendTimeout);

					std::string body = "";

					for (size_t i = 0; i < post_ids.size(); ++i)
					{
						const std::string& id = post_ids[i];
						const std::string& data = post_data[i];

						if (!body.empty())
							body += '&';
						AppendFormValue(id, body);
						body += '=';
						AppendFormValue(data, body);
					}

					request.setContentType("application/x-www-form-urlencoded");
					request.setContentLength(body.size());

					std::ostream& OutputStream = session->sendRequest(request);
					OutputStream << body;

					Result = GetResponse(*session, response);
					responseHeaders = GetResponseHeaders(response);
					completed = true;
				}
				catch (const Poco::Exception& exc)
				{
					if (!suppressErrors)
						LogRequestError(url, exc);
				}
				catch (const std::exception& exc)
				{
					if (!suppressErrors)
						LogRequestError(url, exc.what());
				}
				catch (...)
				{
					if (!suppressErrors)
						LogRequestError(url, "unknown exception");
				}

				const bool success = completed && (int)response.getStatus() >= 200
					&& (int)response.getStatus() < 300;

				EnqueueResult(std::move(Result), std::move(responseHeaders), callbackId, success);
			}
		);

		if (!queued)
			EnqueueResult(std::string(), callbackId, false);

		return true;
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback,
		const std::string& post_data, std::vector<std::string> headers)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPost(url, callback, post_data, "application/x-www-form-urlencoded", headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback, const std::string& post_data, const std::string& content_type, std::vector<std::string> headers)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPost(url, callback, post_data, content_type, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback,
		const std::string& post_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPost(url, callback, post_data, "application/x-www-form-urlencoded", headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback,
		const std::string& post_data, const std::string& content_type, std::vector<std::string> headers,
		long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPost(url, callback, post_data, content_type, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback,
		const std::vector<std::string>& post_ids,
		const std::vector<std::string>& post_data, std::vector<std::string> headers)
	{
		if (post_ids.size() != post_data.size()) {
			Log::GetLog()->error( "Mismatched post_ids and post_data sizes in CreatePostRequest. Request cancelled.");
			return false;
		}

        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPostForm(url, callback, post_ids, post_data, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string& url, const std::function<void(bool, std::string, std::unordered_map<std::string, std::string>)>& callback,
		const std::vector<std::string>& post_ids,
		const std::vector<std::string>& post_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		if (post_ids.size() != post_data.size()) {
			Log::GetLog()->error( "Mismatched post_ids and post_data sizes in CreatePostRequest. Request cancelled.");
			return false;
		}

        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPostForm(url, callback, post_ids, post_data, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	// --- PATCH REQUESTS ---

	bool Requests::impl::LaunchPatch(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule) {
		const uint64_t callbackId = RegisterCallback(callback, pluginModule);

		const bool queued = Submit([this, url, patch_data, content_type, headers, connectionTimeout, receiveTimeout, sendTimeout, suppressErrors, callbackId] {
			std::string Result = "";
			Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
			std::unique_ptr<Poco::Net::HTTPClientSession> session;
			bool completed = false;

			try {
				Poco::Net::HTTPRequest &&request =
					ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_PATCH, 	connectionTimeout,
											receiveTimeout, sendTimeout);

				request.setContentType(content_type);
				request.setContentLength(patch_data.length());

				std::ostream &OutputStream = session->sendRequest(request);
				OutputStream << patch_data;

				Result = GetResponse(*session, response);
				completed = true;
			} catch (const Poco::Exception &exc) {
				if (!suppressErrors) LogRequestError(url, exc);
			}
			catch (const std::exception& exc)
			{
				if (!suppressErrors)
					LogRequestError(url, exc.what());
			}
			catch (...)
			{
				if (!suppressErrors)
					LogRequestError(url, "unknown exception");
			}

			const bool success = completed && (int)response.getStatus() >= 200 && (int)response.getStatus() < 300;

			EnqueueResult(std::move(Result), callbackId, success);
		});

		if (!queued)
			EnqueueResult(std::string(), callbackId, false);

		return true;
	}

	bool Requests::CreatePatchRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, std::vector<std::string> headers)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePatchRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPatch(url, callback, patch_data, "application/x-www-form-urlencoded", headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePatchRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, const std::string &content_type, std::vector<std::string> headers)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePatchRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPatch(url, callback, patch_data, content_type, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePatchRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePatchRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPatch(url, callback, patch_data, "application/x-www-form-urlencoded", headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePatchRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &patch_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreatePatchRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchPatch(url, callback, patch_data, content_type, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	// --- DELETE REQUESTS ---

	bool Requests::impl::LaunchDelete(const std::string &url, const std::function<void(bool, std::string)> &callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout, bool suppressErrors, HMODULE pluginModule)
	{
		const uint64_t callbackId = RegisterCallback(callback, pluginModule);

		const bool queued = Submit([this, url, headers, connectionTimeout, receiveTimeout, sendTimeout, suppressErrors, callbackId] {
			std::string Result = "";
			Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
			std::unique_ptr<Poco::Net::HTTPClientSession> session;
			bool completed = false;

			try {
				Poco::Net::HTTPRequest &&request =
					ConstructRequest(url, session, headers, Poco::Net::HTTPRequest::HTTP_DELETE, connectionTimeout, receiveTimeout, sendTimeout);

				session->sendRequest(request);
				Result = GetResponse(*session, response);
				completed = true;
			} catch (const Poco::Exception &exc) {
				if (!suppressErrors) LogRequestError(url, exc);
			}
			catch (const std::exception& exc)
			{
				if (!suppressErrors)
					LogRequestError(url, exc.what());
			}
			catch (...)
			{
				if (!suppressErrors)
					LogRequestError(url, "unknown exception");
			}

			const bool success = completed && (int)response.getStatus() >= 200 && (int)response.getStatus() < 300;

			EnqueueResult(std::move(Result), callbackId, success);
		});

		if (!queued)
			EnqueueResult(std::string(), callbackId, false);

		return true;
	}

	bool Requests::CreateDeleteRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, std::vector<std::string> headers)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreateDeleteRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchDelete(url, callback, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreateDeleteRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
        auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of CreateDeleteRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		return pimpl->LaunchDelete(url, callback, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	// ! --- DEPRECATED ---

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &post_data, std::vector<std::string> headers)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPost(url, adaptedCallback, post_data, "application/x-www-form-urlencoded", headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &post_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPost(url, adaptedCallback, post_data, "application/x-www-form-urlencoded", headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &post_data, const std::string &content_type, std::vector<std::string> headers)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPost(url, adaptedCallback, post_data, content_type, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::string &post_data, const std::string &content_type, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPost(url, adaptedCallback, post_data, content_type, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::vector<std::string> &post_ids, const std::vector<std::string> &post_data, std::vector<std::string> headers)
	{
		if (post_ids.size() != post_data.size()) {
			Log::GetLog()->error( "Mismatched post_ids and post_data sizes in CreatePostRequest. Request cancelled.");
			return false;
		}

		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPostForm(url, adaptedCallback, post_ids, post_data, headers, 0L, 0L, 0L, suppress_errors, *HModuleOpt);
	}

	bool Requests::CreatePostRequest(const std::string &url, const std::function<void(bool, std::string)> &callback, const std::vector<std::string> &post_ids, const std::vector<std::string> &post_data, std::vector<std::string> headers, long connectionTimeout, long receiveTimeout, long sendTimeout)
	{
		if (post_ids.size() != post_data.size()) {
			Log::GetLog()->error( "Mismatched post_ids and post_data sizes in CreatePostRequest. Request cancelled.");
			return false;
		}

		auto HModuleOpt = TryGetModuleHandleFromAddress(_ReturnAddress());
        if (!HModuleOpt) {
            Log::GetLog()->error( "Failed to get module handle for caller of deprecated CreatePostRequest. Request cancelled. Error code: {}", GetLastError());
            return false;
        }

		auto adaptedCallback = DeprecatedCallbackAdapter(callback);

		return pimpl->LaunchPostForm(url, adaptedCallback, post_ids, post_data, headers, connectionTimeout, receiveTimeout, sendTimeout, suppress_errors, *HModuleOpt);
	}

	// --- UTILITY ---

	bool Requests::GetFileLastModified(const std::string& url, std::string& lastModified)
	{
		lastModified.clear();

		try
		{
			Poco::URI currentUri(url);
			if (!IsSupportedHTTPURI(currentUri))
			{
				Log::GetLog()->error("HTTP HEAD request rejected an unsupported or invalid URL");
				return false;
			}

			const auto requestDeadline = std::chrono::steady_clock::now() + std::chrono::minutes(1);
			for (std::size_t redirectCount = 0;; ++redirectCount)
			{
				if (std::chrono::steady_clock::now() >= requestDeadline)
				{
					throw Poco::TimeoutException("HTTP HEAD request exceeded the time limit");
				}

				auto session = CreateUtilitySession(currentUri);
				session->setConnectTimeout(Poco::Timespan(15, 0));
				session->setReceiveTimeout(Poco::Timespan(15, 0));
				Poco::Net::HTTPRequest request(
					Poco::Net::HTTPRequest::HTTP_HEAD, GetRequestTarget(currentUri), Poco::Net::HTTPMessage::HTTP_1_1);
				session->sendRequest(request);

				Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
				std::istream& responseStream = session->receiveResponse(response);

				if (IsRedirectStatus(response.getStatus()))
				{
					if (redirectCount >= MaxUtilityRedirects || !response.has("Location"))
					{
						Log::GetLog()->error("HTTP HEAD request to '{}' exceeded the redirect limit or omitted Location",
							currentUri.getHost());
						return false;
					}

					Poco::URI nextUri;
					if (!ResolveRedirect(currentUri, response.get("Location"), nextUri))
					{
						Log::GetLog()->error("HTTP HEAD request to '{}' received an unsafe redirect", currentUri.getHost());
						return false;
					}

					currentUri = nextUri;
					continue;
				}

				if (response.getStatus() < 200 || response.getStatus() >= 300 || !response.has("Last-Modified"))
					return false;

				lastModified = response.get("Last-Modified");
				return true;
			}
		}
		catch (const Poco::Exception&)
		{
			throw;
		}
		catch (const std::exception& exc)
		{
			Log::GetLog()->error("HTTP HEAD request failed: {}", exc.what());
			return false;
		}
	}

	bool Requests::DownloadFile(
		const std::string& url,
		const std::string& localPath,
		std::vector<std::string> headers)
	{
		return DownloadFile(url, localPath, std::move(headers), 0);
	}

	bool Requests::DownloadFile(
		const std::string& url,
		const std::string& localPath,
		std::vector<std::string> headers,
		std::uint64_t maximumBytes)
	{
		std::string ignoredLastModified;
		return DownloadFile(url, localPath, std::move(headers), maximumBytes, ignoredLastModified);
	}

	bool Requests::DownloadFile(
		const std::string& url,
		const std::string& localPath,
		std::vector<std::string> headers,
		std::uint64_t maximumBytes,
		std::string& lastModified)
	{
		lastModified.clear();

		try
		{
			Poco::URI currentUri(url);
			if (!IsSupportedHTTPURI(currentUri))
			{
				Log::GetLog()->error("HTTP download rejected an unsupported or invalid URL");
				return false;
			}

			bool allowSensitiveHeaders = true;
			const auto downloadDeadline = std::chrono::steady_clock::now() + std::chrono::minutes(10);
			for (std::size_t redirectCount = 0;; ++redirectCount)
			{
				if (std::chrono::steady_clock::now() >= downloadDeadline)
					throw Poco::TimeoutException("HTTP download exceeded the time limit");

				auto session = CreateUtilitySession(currentUri);
				Poco::Net::HTTPRequest request(
					Poco::Net::HTTPRequest::HTTP_GET, GetRequestTarget(currentUri), Poco::Net::HTTPMessage::HTTP_1_1);
				AddRequestHeaders(request, headers, allowSensitiveHeaders);
				session->sendRequest(request);

				Poco::Net::HTTPResponse response(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
				std::istream& responseStream = session->receiveResponse(response);

				if (IsRedirectStatus(response.getStatus()))
				{
					if (redirectCount >= MaxUtilityRedirects || !response.has("Location"))
					{
						Log::GetLog()->error("HTTP download from '{}' exceeded the redirect limit or omitted Location",
							currentUri.getHost());
						return false;
					}

					Poco::URI nextUri;
					if (!ResolveRedirect(currentUri, response.get("Location"), nextUri))
					{
						Log::GetLog()->error("HTTP download from '{}' received an unsafe redirect", currentUri.getHost());
						return false;
					}

					if (!IsSameOrigin(currentUri, nextUri))
						allowSensitiveHeaders = false;

					currentUri = nextUri;
					continue;
				}

				if (response.getStatus() != Poco::Net::HTTPResponse::HTTP_OK)
					return false;
				const std::string responseLastModified = response.has("Last-Modified")
					? response.get("Last-Modified")
					: std::string{};

				const Poco::Int64 contentLength = response.getContentLength64();
				if (maximumBytes > 0 && contentLength >= 0
					&& static_cast<std::uint64_t>(contentLength) > maximumBytes)
				{
					Log::GetLog()->error("HTTP download from '{}' exceeds the configured size limit", currentUri.getHost());
					return false;
				}

				std::ofstream outFile(localPath, std::ios::binary | std::ios::trunc);
				if (!outFile)
				{
					Log::GetLog()->error("Writing the file '{}' failed", localPath);
					return false;
				}

				std::array<char, 64 * 1024> copyBuffer{};
				std::uint64_t bytesWritten = 0;
				while (responseStream)
				{
					if (std::chrono::steady_clock::now() >= downloadDeadline)
					{
						throw Poco::TimeoutException("HTTP download exceeded the time limit");
					}

					const int firstByte = responseStream.get();
					if (firstByte == std::char_traits<char>::eof())
						break;
					if (std::chrono::steady_clock::now() >= downloadDeadline)
						throw Poco::TimeoutException("HTTP download exceeded the time limit");

					copyBuffer[0] = static_cast<char>(firstByte);
					std::streamsize bytesRead = 1;
					const std::streamsize bufferedBytes = responseStream.rdbuf()->in_avail();
					if (bufferedBytes > 0)
					{
						const std::streamsize maximumAdditionalBytes =
							static_cast<std::streamsize>(copyBuffer.size() - 1);
						const std::streamsize additionalBytes =
							bufferedBytes < maximumAdditionalBytes ? bufferedBytes : maximumAdditionalBytes;
						responseStream.read(copyBuffer.data() + 1, additionalBytes);
						bytesRead += responseStream.gcount();
					}

					const std::uint64_t chunkSize = static_cast<std::uint64_t>(bytesRead);
					if (maximumBytes > 0 && (bytesWritten > maximumBytes || chunkSize > maximumBytes - bytesWritten))
					{
						Log::GetLog()->error("HTTP download from '{}' exceeded the configured size limit", currentUri.getHost());
						return false;
					}

					outFile.write(copyBuffer.data(), bytesRead);
					if (!outFile)
						return false;
					bytesWritten += chunkSize;
				}

				if (responseStream.bad())
					return false;
				if (contentLength >= 0 && bytesWritten != static_cast<std::uint64_t>(contentLength))
				{
					Log::GetLog()->error("HTTP download from '{}' ended before Content-Length bytes were received",
						currentUri.getHost());
					return false;
				}
				outFile.close();
				if (!outFile)
				{
					Log::GetLog()->error("Writing the file '{}' failed", localPath);
					return false;
				}

				lastModified = responseLastModified;
				return true;
			}
		}
		catch (const Poco::Exception&)
		{
			throw;
		}
		catch (const std::exception& exc)
		{
			Log::GetLog()->error("HTTP download failed: {}", exc.what());
			return false;
		}
	}

	bool Requests::impl::Submit(Task task)
	{
		std::unique_lock<std::mutex> lock(pool_mutex_);

		if (stopping_)
			return false;

		// Idle workers take queued tasks first; a new worker starts only when all are busy
		if (static_cast<int>(tasks_.size()) < idle_threads_ || (max_threads_ > 0 && active_threads_ >= max_threads_))
		{
			tasks_.push_back(std::move(task));
			wake_.notify_one();
			return true;
		}

		++active_threads_;
		lock.unlock();

		try
		{
			std::thread(&impl::Worker, this, std::move(task)).detach();
			return true;
		}
		catch (const std::exception& error)
		{
			lock.lock();
			--active_threads_;
			Log::GetLog()->error("Failed to start a request thread - {}", error.what());
			return false;
		}
	}

	void Requests::impl::Worker(Task task)
	{
		for (;;)
		{
			// Each task catches its own exceptions; this keeps a stray one from ending the server
			try
			{
				task();
			}
			catch (...)
			{
			}
			task = nullptr;

			std::unique_lock<std::mutex> lock(pool_mutex_);
			++idle_threads_;
			const bool has_task = wake_.wait_for(lock, std::chrono::seconds(30),
				[this] { return stopping_ || !tasks_.empty(); }) && !stopping_;
			--idle_threads_;

			if (!has_task)
			{
				--active_threads_;
				return;
			}

			task = std::move(tasks_.front());
			tasks_.pop_front();
		}
	}

	void Requests::impl::Shutdown()
	{
		// Not waited for: at process exit the workers are already gone
		std::lock_guard<std::mutex> lock(pool_mutex_);
		stopping_ = true;
		tasks_.clear();
		wake_.notify_all();
	}

	void Requests::impl::Update() {
		std::vector<RequestData> requests_temp;
		{
			std::lock_guard<std::mutex> lock(RequestMutex_);
			if (RequestsVec_.empty()) {
				return;
			}
			requests_temp = std::move(RequestsVec_);
		}

		for (auto& request : requests_temp) {
			if (request.callbackId == 0) {
				Log::GetLog()->critical("Received HTTP response with invalid callback ID 0. This is not supposed to happen. Report this to a maintainer. The response will be discarded and the callback will not be invoked.");
				continue;
			}

			CallbackVariant callback;
			HMODULE owner = nullptr;
			{
				std::lock_guard<std::mutex> lock(CallbackMutex_);
				auto it = CallbacksMap_.find(request.callbackId);

				if (it == CallbacksMap_.end()) {
					Log::GetLog()->debug("Received HTTP response for unknown request ID {}. This likely means the owning plugin was unloaded before the response was received. The callback will not be invoked.", request.callbackId);
					continue;
				}

				callback = std::move(it->second.callback);
				owner = it->second.pluginModule;
				CallbacksMap_.erase(it);
			}

			// Safe to invoke unlocked: `PluginManager::UnloadPlugin` runs on the game thread, same as Update().
			// Caveat: self-unload from inside a callback is unsupported.
			// One plugin's callback throwing must not lose the responses of the others behind it.
			const std::string plugin = AsaApi::Commands::ModuleLabel(owner);
			const CrashDiagnostics::Activity activity("HTTP response callback", owner, plugin, {}, request.callbackId);
			try
			{
				std::visit([&](auto&& cb) {
					using T = std::decay_t<decltype(cb)>;

					if constexpr (std::is_same_v<T, std::function<void(bool, std::string)>>){
						cb(request.success, std::move(request.result));
					} else if constexpr (std::is_same_v<T, std::function<void(bool, std::string,std::unordered_map<std::string, std::string>)>>) {
						cb(request.success, std::move(request.result), std::move(request.headers));
					}

				}, callback);
			}
			catch (const std::exception& error)
			{
				AsaApi::Commands::ReportCallbackException("HTTP response callback",
					FString(std::to_string(request.callbackId)), owner, error.what());
			}
			catch (...)
			{
				AsaApi::Commands::ReportCallbackException("HTTP response callback",
					FString(std::to_string(request.callbackId)), owner, nullptr);
			}
		}
	}

} // namespace API
