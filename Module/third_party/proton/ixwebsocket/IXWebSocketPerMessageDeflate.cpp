

#include <cstdint>

#include "IXWebSocketPerMessageDeflate.h"

#include "IXUniquePtr.h"
#include "IXWebSocketPerMessageDeflateCodec.h"
#include "IXWebSocketPerMessageDeflateOptions.h"

namespace ix
{
    WebSocketPerMessageDeflate::WebSocketPerMessageDeflate()
        : _compressor(ix::make_unique<WebSocketPerMessageDeflateCompressor>())
        , _decompressor(ix::make_unique<WebSocketPerMessageDeflateDecompressor>())
    {
        ;
    }

    WebSocketPerMessageDeflate::~WebSocketPerMessageDeflate()
    {
        ;
    }

    bool WebSocketPerMessageDeflate::init(
        const WebSocketPerMessageDeflateOptions& perMessageDeflateOptions)
    {
        bool clientNoContextTakeover = perMessageDeflateOptions.getClientNoContextTakeover();

        uint8_t deflateBits = perMessageDeflateOptions.getClientMaxWindowBits();
        uint8_t inflateBits = perMessageDeflateOptions.getServerMaxWindowBits();

        return _compressor->init(deflateBits, clientNoContextTakeover) &&
               _decompressor->init(inflateBits, clientNoContextTakeover);
    }

    bool WebSocketPerMessageDeflate::compress(const IXWebSocketSendData& in, std::string& out)
    {
        return _compressor->compress(in, out);
    }

    bool WebSocketPerMessageDeflate::compress(const std::string& in, std::string& out)
    {
        return _compressor->compress(in, out);
    }

    bool WebSocketPerMessageDeflate::decompress(const std::string& in, std::string& out)
    {
        return _decompressor->decompress(in, out);
    }

} 
