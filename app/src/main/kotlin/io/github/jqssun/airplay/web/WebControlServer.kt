package io.github.jqssun.airplay.web

import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.OutputStream
import java.net.InetSocketAddress
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketException
import java.net.SocketTimeoutException
import java.net.URLDecoder
import java.nio.charset.StandardCharsets
import java.util.Locale
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ExecutorService
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.ThreadFactory
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

/**
 * Lightweight, zero-dependency embedded HTTP control & EQ server
 * inspired by airplay-esp32's web interface.
 */
class WebControlServer(
    val port: Int,
    private val callbacks: Callbacks,
) {
    interface Callbacks {
        fun getStatusJson(): String
        fun getLogsText(): String
        fun getPref(key: String): String?
        fun setPref(key: String, value: String): Boolean
        fun playbackAction(action: String): Boolean
    }

    private val runningFlag = AtomicBoolean(false)
    val isRunning: Boolean
        get() = runningFlag.get()

    private val lifecycleLock = Any()
    @Volatile private var serverSocket: ServerSocket? = null
    @Volatile private var acceptThread: Thread? = null
    @Volatile private var executor: ExecutorService? = null

    fun start(): Boolean = synchronized(lifecycleLock) {
        if (runningFlag.get()) return true
        val socket = try {
            ServerSocket().apply {
                reuseAddress = true
                bind(InetSocketAddress(port))
            }
        } catch (_: IOException) {
            return false
        }

        val poolId = AtomicInteger(1)
        val workerFactory = ThreadFactory { runnable ->
            Thread(runnable, "WebControlWorker-${poolId.getAndIncrement()}").apply {
                isDaemon = true
            }
        }
        val pool = ThreadPoolExecutor(
            WORKER_THREADS,
            WORKER_THREADS,
            30L,
            TimeUnit.SECONDS,
            ArrayBlockingQueue(MAX_QUEUED_CONNECTIONS),
            workerFactory,
            ThreadPoolExecutor.AbortPolicy(),
        )

        serverSocket = socket
        executor = pool
        runningFlag.set(true)

        val thread = Thread({ acceptLoop(socket, pool) }, "WebControlAccept").apply {
            isDaemon = true
            start()
        }
        acceptThread = thread
        return true
    }

    fun stop() = synchronized(lifecycleLock) {
        runningFlag.set(false)
        val socket = serverSocket
        serverSocket = null
        try {
            socket?.close()
        } catch (_: IOException) {
        }

        val thread = acceptThread
        acceptThread = null
        if (thread != null && thread !== Thread.currentThread()) {
            thread.interrupt()
            try {
                thread.join(1000L)
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        }

        val pool = executor
        executor = null
        if (pool != null) {
            pool.shutdownNow()
            try {
                pool.awaitTermination(1000L, TimeUnit.MILLISECONDS)
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        }
    }

    private fun acceptLoop(socket: ServerSocket, pool: ExecutorService) {
        while (runningFlag.get() && !socket.isClosed) {
            val client = try {
                socket.accept()
            } catch (_: SocketException) {
                break
            } catch (_: IOException) {
                if (!runningFlag.get() || socket.isClosed) break
                continue
            }

            try {
                pool.execute { handleClient(client) }
            } catch (_: RejectedExecutionException) {
                safeClose(client)
            }
        }
    }

    private fun handleClient(socket: Socket) {
        socket.use { s ->
            try {
                s.soTimeout = SOCKET_TIMEOUT_MS
                val input = BufferedInputStream(s.getInputStream())
                val output = s.getOutputStream()

                val request = when (val parsed = readHttpRequest(input)) {
                    is ParseResult.Ok -> parsed.request
                    is ParseResult.Error -> {
                        writeError(output, parsed.statusCode, parsed.reason, parsed.message)
                        return
                    }
                    ParseResult.Empty -> return
                }

                route(request, output)
            } catch (_: SocketTimeoutException) {
                // Client timed out; close quietly.
            } catch (_: IOException) {
                // Client disconnected or network error.
            } catch (_: Exception) {
                try {
                    writeError(s.getOutputStream(), 500, "Internal Server Error", "Internal error")
                } catch (_: IOException) {
                }
            }
        }
    }

    private fun route(req: HttpRequest, output: OutputStream) {
        val path = req.path
        val method = req.method

        when (path) {
            "/" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                writeResponse(output, 200, "OK", "text/html; charset=utf-8", INDEX_HTML)
            }
            "/eq" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                writeResponse(output, 200, "OK", "text/html; charset=utf-8", EQ_HTML)
            }
            "/logs" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                writeResponse(output, 200, "OK", "text/html; charset=utf-8", LOGS_HTML)
            }
            "/api/status" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                val json = callbacks.getStatusJson()
                writeResponse(output, 200, "OK", "application/json; charset=utf-8", json, noStore = true)
            }
            "/api/logs" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                val logs = callbacks.getLogsText()
                writeResponse(output, 200, "OK", "text/plain; charset=utf-8", logs, noStore = true)
            }
            "/api/settings" -> {
                if (method != "GET") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                val sb = StringBuilder()
                sb.append('{')
                var first = true
                for (key in ALLOWED_SETTINGS) {
                    if (!first) sb.append(',')
                    first = false
                    sb.append('"').append(jsonEscape(key)).append("\":")
                    val value = callbacks.getPref(key)
                    if (value == null) {
                        sb.append("null")
                    } else {
                        sb.append('"').append(jsonEscape(value)).append('"')
                    }
                }
                sb.append('}')
                writeResponse(output, 200, "OK", "application/json; charset=utf-8", sb.toString(), noStore = true)
            }
            "/api/setting" -> {
                if (method != "POST") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                val params = parseBodyParams(req.headers["content-type"], req.body)
                if (params == null) {
                    writeResponse(output, 400, "Bad Request", "application/json; charset=utf-8", "{\"ok\":false}", noStore = true)
                    return
                }
                val key = params["key"]
                val value = params["value"]
                if (key == null || value == null || key !in ALLOWED_SETTINGS) {
                    writeResponse(output, 400, "Bad Request", "application/json; charset=utf-8", "{\"ok\":false}", noStore = true)
                    return
                }
                val ok = callbacks.setPref(key, value)
                writeResponse(
                    output,
                    if (ok) 200 else 400,
                    if (ok) "OK" else "Bad Request",
                    "application/json; charset=utf-8",
                    if (ok) "{\"ok\":true}" else "{\"ok\":false}",
                    noStore = true,
                )
            }
            "/api/playback" -> {
                if (method != "POST") {
                    writeError(output, 405, "Method Not Allowed", "Method not allowed")
                    return
                }
                val params = parseBodyParams(req.headers["content-type"], req.body)
                if (params == null) {
                    writeResponse(output, 400, "Bad Request", "application/json; charset=utf-8", "{\"ok\":false}", noStore = true)
                    return
                }
                val action = params["action"]
                if (action == null || action !in ALLOWED_PLAYBACK_ACTIONS) {
                    writeResponse(output, 400, "Bad Request", "application/json; charset=utf-8", "{\"ok\":false}", noStore = true)
                    return
                }
                val ok = callbacks.playbackAction(action)
                writeResponse(
                    output,
                    if (ok) 200 else 400,
                    if (ok) "OK" else "Bad Request",
                    "application/json; charset=utf-8",
                    if (ok) "{\"ok\":true}" else "{\"ok\":false}",
                    noStore = true,
                )
            }
            else -> {
                writeError(output, 404, "Not Found", "Not found")
            }
        }
    }

    private sealed class ParseResult {
        data class Ok(val request: HttpRequest) : ParseResult()
        data class Error(val statusCode: Int, val reason: String, val message: String) : ParseResult()
        object Empty : ParseResult()
    }

    private class HttpRequest(
        val method: String,
        val path: String,
        val headers: Map<String, String>,
        val body: String,
    )

    private fun readHttpRequest(input: BufferedInputStream): ParseResult {
        val requestLine = readAsciiLine(input, MAX_LINE_BYTES)
            ?: return ParseResult.Empty
        if (requestLine.isEmpty()) return ParseResult.Empty

        val parts = requestLine.split(' ')
        if (parts.size != 3) {
            return ParseResult.Error(400, "Bad Request", "Malformed request line")
        }
        val method = parts[0].trim().uppercase(Locale.ROOT)
        val rawTarget = parts[1].trim()
        val version = parts[2].trim()

        if (method.isEmpty() || !rawTarget.startsWith("/") || !version.startsWith("HTTP/")) {
            return ParseResult.Error(400, "Bad Request", "Malformed request line")
        }

        val qIdx = rawTarget.indexOf('?')
        val path = if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget

        val headers = LinkedHashMap<String, String>()
        var totalHeaderBytes = requestLine.length
        while (true) {
            val line = readAsciiLine(input, MAX_LINE_BYTES)
                ?: return ParseResult.Error(400, "Bad Request", "Unexpected end of headers")
            if (line.isEmpty()) break
            totalHeaderBytes += line.length
            if (totalHeaderBytes > MAX_HEADER_BYTES || headers.size >= MAX_HEADERS) {
                return ParseResult.Error(400, "Bad Request", "Headers too large")
            }
            val colon = line.indexOf(':')
            if (colon <= 0) {
                return ParseResult.Error(400, "Bad Request", "Malformed header")
            }
            val name = line.substring(0, colon).trim().lowercase(Locale.ROOT)
            val value = line.substring(colon + 1).trim()
            headers[name] = value
        }

        val contentLengthHeader = headers["content-length"]
        val contentLength = if (contentLengthHeader != null) {
            val parsed = contentLengthHeader.toLongOrNull()
                ?: return ParseResult.Error(400, "Bad Request", "Invalid Content-Length")
            if (parsed < 0) {
                return ParseResult.Error(400, "Bad Request", "Invalid Content-Length")
            }
            if (parsed > MAX_BODY_BYTES) {
                return ParseResult.Error(413, "Payload Too Large", "Request body exceeds 64 KB limit")
            }
            parsed.toInt()
        } else {
            0
        }

        val body = if (contentLength > 0) {
            val bytes = readExactBytes(input, contentLength)
                ?: return ParseResult.Error(400, "Bad Request", "Incomplete request body")
            String(bytes, StandardCharsets.UTF_8)
        } else {
            ""
        }

        return ParseResult.Ok(HttpRequest(method, path, headers, body))
    }

    private fun readAsciiLine(input: BufferedInputStream, maxBytes: Int): String? {
        val out = ByteArrayOutputStream()
        var sawAny = false
        while (true) {
            val b = input.read()
            if (b == -1) {
                return if (!sawAny) null else out.toString("ISO-8859-1").trimEnd('\r')
            }
            sawAny = true
            if (b == '\n'.code) {
                return out.toString("ISO-8859-1").trimEnd('\r')
            }
            if (out.size() >= maxBytes) {
                throw IOException("Line too long")
            }
            out.write(b)
        }
    }

    private fun readExactBytes(input: BufferedInputStream, length: Int): ByteArray? {
        val buf = ByteArray(length)
        var offset = 0
        while (offset < length) {
            val n = input.read(buf, offset, length - offset)
            if (n < 0) return null
            offset += n
        }
        return buf
    }

    private fun writeError(output: OutputStream, status: Int, reason: String, message: String) {
        val body = "<!DOCTYPE html><html><head><meta charset='UTF-8'><title>$status ${htmlEscape(reason)}</title></head>" +
            "<body style='background:#000;color:#f4f4f5;font-family:system-ui,sans-serif;padding:24px'>" +
            "<h1>$status ${htmlEscape(reason)}</h1><p>${htmlEscape(message)}</p></body></html>"
        writeResponse(output, status, reason, "text/html; charset=utf-8", body, noStore = true)
    }

    private fun writeResponse(
        output: OutputStream,
        status: Int,
        reason: String,
        contentType: String,
        body: String,
        noStore: Boolean = false,
    ) {
        val bytes = body.toByteArray(StandardCharsets.UTF_8)
        val header = buildString {
            append("HTTP/1.1 ").append(status).append(' ').append(reason).append("\r\n")
            append("Content-Type: ").append(contentType).append("\r\n")
            append("Content-Length: ").append(bytes.size).append("\r\n")
            append("X-Content-Type-Options: nosniff\r\n")
            if (noStore) {
                append("Cache-Control: no-store\r\n")
            }
            append("Connection: close\r\n\r\n")
        }
        output.write(header.toByteArray(StandardCharsets.ISO_8859_1))
        output.write(bytes)
        output.flush()
    }

    private fun safeClose(socket: Socket) {
        try {
            socket.close()
        } catch (_: IOException) {
        }
    }

    companion object {
        const val MAX_BODY_BYTES = 64 * 1024
        private const val MAX_LINE_BYTES = 4096
        private const val MAX_HEADER_BYTES = 16 * 1024
        private const val MAX_HEADERS = 100
        private const val SOCKET_TIMEOUT_MS = 5000
        private const val WORKER_THREADS = 4
        private const val MAX_QUEUED_CONNECTIONS = 32

        val ALLOWED_SETTINGS: Set<String> = linkedSetOf(
            "server_name",
            "audio_channel_mode",
            "audio_mute_left",
            "audio_mute_right",
            "audio_invert_left",
            "audio_invert_right",
            "audio_delay_left_us",
            "audio_delay_right_us",
            "audio_loudness_enabled",
            "audio_loudness_ref_db",
            "audio_eq_enabled",
            "audio_eq_preamp_db",
            "audio_eq_bands",
            "audio_xover_enabled",
            "audio_xover_hz",
            "audio_xover_slope_db",
            "audio_xover_tweeter",
            "sync_client_volume",
        )

        val ALLOWED_PLAYBACK_ACTIONS: Set<String> = setOf("play_pause", "next", "prev")

        fun jsonEscape(value: String): String {
            val sb = StringBuilder(value.length + 16)
            for (ch in value) {
                when (ch) {
                    '\\' -> sb.append("\\\\")
                    '"' -> sb.append("\\\"")
                    '\b' -> sb.append("\\b")
                    '\u000C' -> sb.append("\\f")
                    '\n' -> sb.append("\\n")
                    '\r' -> sb.append("\\r")
                    '\t' -> sb.append("\\t")
                    else -> {
                        if (ch.code < 0x20) {
                            sb.append(String.format(Locale.ROOT, "\\u%04x", ch.code))
                        } else {
                            sb.append(ch)
                        }
                    }
                }
            }
            return sb.toString()
        }

        fun htmlEscape(value: String): String {
            val sb = StringBuilder(value.length + 16)
            for (ch in value) {
                when (ch) {
                    '&' -> sb.append("&amp;")
                    '<' -> sb.append("&lt;")
                    '>' -> sb.append("&gt;")
                    '"' -> sb.append("&quot;")
                    '\'' -> sb.append("&#39;")
                    else -> sb.append(ch)
                }
            }
            return sb.toString()
        }

        private fun parseBodyParams(contentType: String?, body: String): Map<String, String>? {
            val trimmed = body.trim()
            if (trimmed.isEmpty()) return emptyMap()
            val isJson = (contentType?.lowercase(Locale.ROOT)?.contains("application/json") == true) ||
                trimmed.startsWith('{')
            return if (isJson) parseFlatJson(trimmed) else parseFormUrlEncoded(body)
        }

        private fun parseFormUrlEncoded(body: String): Map<String, String>? {
            val map = LinkedHashMap<String, String>()
            for (pair in body.split('&')) {
                if (pair.isEmpty()) continue
                val eq = pair.indexOf('=')
                try {
                    if (eq < 0) {
                        map[URLDecoder.decode(pair, "UTF-8")] = ""
                    } else {
                        val k = URLDecoder.decode(pair.substring(0, eq), "UTF-8")
                        val v = URLDecoder.decode(pair.substring(eq + 1), "UTF-8")
                        map[k] = v
                    }
                } catch (_: IllegalArgumentException) {
                    return null
                }
            }
            return map
        }

        /**
         * Minimal flat JSON object parser: parses {"k":"v", "flag":true, "num":42}
         * into Map<String, String>. Rejects nested objects/arrays and invalid syntax.
         */
        private fun parseFlatJson(src: String): Map<String, String>? {
            var i = 0
            val n = src.length

            fun skipWs() {
                while (i < n && src[i].isWhitespace()) i++
            }

            fun parseString(): String? {
                if (i >= n || src[i] != '"') return null
                i++
                val sb = StringBuilder()
                while (i < n) {
                    val ch = src[i++]
                    when (ch) {
                        '"' -> return sb.toString()
                        '\\' -> {
                            if (i >= n) return null
                            when (val esc = src[i++]) {
                                '"' -> sb.append('"')
                                '\\' -> sb.append('\\')
                                '/' -> sb.append('/')
                                'b' -> sb.append('\b')
                                'f' -> sb.append('\u000C')
                                'n' -> sb.append('\n')
                                'r' -> sb.append('\r')
                                't' -> sb.append('\t')
                                'u' -> {
                                    if (i + 4 > n) return null
                                    val hex = src.substring(i, i + 4)
                                    val code = hex.toIntOrNull(16) ?: return null
                                    sb.append(code.toChar())
                                    i += 4
                                }
                                else -> return null
                            }
                        }
                        else -> {
                            if (ch.code < 0x20) return null
                            sb.append(ch)
                        }
                    }
                }
                return null
            }

            fun parsePrimitive(): String? {
                val start = i
                while (i < n && src[i] != ',' && src[i] != '}' && !src[i].isWhitespace()) i++
                if (i == start) return null
                val token = src.substring(start, i)
                return when {
                    token == "true" || token == "false" -> token
                    token == "null" -> null
                    token.matches(Regex("-?(?:0|[1-9]\\d*)(?:\\.\\d+)?(?:[eE][+-]?\\d+)?")) -> token
                    else -> null
                }
            }

            skipWs()
            if (i >= n || src[i] != '{') return null
            i++
            skipWs()
            val result = LinkedHashMap<String, String>()
            if (i < n && src[i] == '}') {
                i++
                skipWs()
                return if (i == n) result else null
            }

            while (i < n) {
                skipWs()
                val key = parseString() ?: return null
                skipWs()
                if (i >= n || src[i] != ':') return null
                i++
                skipWs()
                if (i >= n) return null
                val value = if (src[i] == '"') {
                    parseString() ?: return null
                } else {
                    parsePrimitive() ?: return null
                }
                result[key] = value
                skipWs()
                if (i >= n) return null
                when (src[i]) {
                    ',' -> i++
                    '}' -> {
                        i++
                        skipWs()
                        return if (i == n) result else null
                    }
                    else -> return null
                }
            }
            return null
        }

        private const val SHARED_CSS = """
:root{--bg:#000;--panel:#0f0f10;--panel2:#17171a;--line:rgba(255,255,255,.08);--line2:rgba(255,255,255,.16);--text:#f4f4f5;--muted:#8d8d93;--accent:#8b7bff;--ok:#49c98a;--warn:#e7b34b;--err:#ff6b6b;--glow:linear-gradient(90deg,#3b5bff,#8b5cff 50%,#ff3d7f)}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:-apple-system,'SF Pro Display','Helvetica Neue',system-ui,sans-serif;-webkit-font-smoothing:antialiased;background:var(--bg) radial-gradient(1200px 500px at 50% -200px,rgba(110,90,255,.16),transparent 70%) no-repeat;min-height:100vh;padding:20px;color:var(--text)}
a{color:var(--accent);text-decoration:none}
.wrap{max-width:960px;margin:0 auto}
.header{text-align:center;padding:22px 0 18px}
.header h1{font-size:26px;font-weight:300;letter-spacing:.5px;margin-bottom:6px}
.header p{color:var(--muted);font-size:13px}
.header::after{content:'';display:block;width:56px;height:3px;margin:14px auto 0;border-radius:2px;background:var(--glow)}
.nav{display:flex;justify-content:center;gap:8px;flex-wrap:wrap;margin-bottom:16px}
.status-bar{background:var(--panel2);border:1px solid var(--line);border-radius:14px;padding:14px 16px;margin-bottom:16px;text-align:center;font-size:14px}
.status-bar.ok{background:rgba(48,209,88,.10);border-color:rgba(48,209,88,.35);color:#7ee2a0}
.status-bar.err{background:rgba(255,69,58,.12);border-color:rgba(255,69,58,.4);color:#ff8a80}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(280px,1fr));gap:14px}
.card{background:var(--panel);border:1px solid var(--line);border-radius:16px;padding:18px;margin-bottom:14px}
.card h2{font-size:11px;font-weight:600;text-transform:uppercase;letter-spacing:1.6px;color:var(--muted);margin-bottom:14px}
.row{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin-bottom:10px}
.field{margin-bottom:12px}
.field label{display:flex;justify-content:space-between;font-size:12px;color:var(--muted);margin-bottom:6px}
select,input[type=text],input[type=number],textarea{width:100%;padding:10px 12px;background:#0a0a0b;border:1px solid var(--line2);border-radius:10px;color:var(--text);font:inherit;font-size:14px}
textarea{font-family:ui-monospace,Menlo,Consolas,monospace;font-size:12px;min-height:110px;resize:vertical}
select:focus,input:focus,textarea:focus{outline:none;border-color:var(--accent)}
input[type=range]{width:100%;accent-color:var(--accent)}
input[type=checkbox]{width:18px;height:18px;accent-color:var(--accent);vertical-align:middle}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 18px;border:none;border-radius:999px;font:inherit;font-size:13px;font-weight:600;letter-spacing:.2px;cursor:pointer;text-decoration:none;transition:opacity .15s,border-color .15s}
.btn:hover{opacity:.88}
.btn-primary{background:#fff;color:#000}
.btn-secondary{background:transparent;color:var(--text);border:1px solid var(--line2)}
.btn-secondary:hover{border-color:#fff}
.btn-danger{background:transparent;color:#ff8a80;border:1px solid rgba(255,69,58,.5)}
.btn-sm{padding:6px 12px;font-size:12px}
.info-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.info-item{background:var(--panel2);padding:10px 12px;border-radius:10px}
.info-item label{display:block;font-size:10px;color:var(--muted);text-transform:uppercase;letter-spacing:1px;margin-bottom:3px}
.info-item span{font-size:13px;font-weight:500;word-break:break-word}
.msg{font-size:12px;color:var(--muted);margin-top:8px;min-height:16px}
.msg.ok{color:#7ee2a0}
.msg.err{color:#ff8a80}
.switch{display:flex;align-items:center;gap:10px;cursor:pointer;font-size:14px}
.tbl-wrap{overflow-x:auto;margin-bottom:10px}
table{width:100%;border-collapse:collapse;font-size:13px}
th,td{padding:6px;text-align:left;border-bottom:1px solid var(--line)}
th{font-size:10px;text-transform:uppercase;letter-spacing:1px;color:var(--muted)}
td select,td input[type=number]{padding:6px 8px;font-size:12px;min-width:74px}
"""

        private const val INDEX_HTML = """<!DOCTYPE html><html lang='en'><head>
<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
<title>Android AirPlay</title>
<style>$SHARED_CSS</style>
</head><body><div class='wrap'>
<div class='header'><h1 id='title'>Android AirPlay</h1><p>Web Control &amp; DSP Dashboard</p></div>
<div class='nav'>
<a href='/' class='btn btn-primary btn-sm'>Dashboard</a>
<a href='/eq' class='btn btn-secondary btn-sm'>EQ &amp; Crossover</a>
<a href='/logs' class='btn btn-secondary btn-sm'>Live Logs</a>
</div>
<div id='status-bar' class='status-bar'>Loading status...</div>
<div class='grid'>
<div class='card'>
<h2>Playback</h2>
<div class='row'>
<button type='button' class='btn btn-secondary' onclick="sendPlayback('prev')">Previous</button>
<button type='button' class='btn btn-primary' onclick="sendPlayback('play_pause')">Play / Pause</button>
<button type='button' class='btn btn-secondary' onclick="sendPlayback('next')">Next</button>
</div>
<div id='playback-msg' class='msg'>Use buttons to control the active AirPlay sender.</div>
</div>
<div class='card'>
<h2>Now Playing &amp; Connection</h2>
<div class='info-grid'>
<div class='info-item'><label>State</label><span id='st-state'>-</span></div>
<div class='info-item'><label>Client</label><span id='st-client'>-</span></div>
<div class='info-item'><label>Title</label><span id='st-title'>-</span></div>
<div class='info-item'><label>Artist</label><span id='st-artist'>-</span></div>
<div class='info-item'><label>Codec / Rate</label><span id='st-audio'>-</span></div>
<div class='info-item'><label>Volume</label><span id='st-vol'>-</span></div>
</div>
</div>
<div class='card'>
<h2>Channel Mode</h2>
<div class='field'>
<label for='ch-mode'>Routing</label>
<select id='ch-mode'>
<option value='stereo'>Stereo</option>
<option value='mono'>Mono (L+R)</option>
<option value='left'>Left only</option>
<option value='right'>Right only</option>
</select>
</div>
<div id='ch-msg' class='msg'></div>
</div>
<div class='card'>
<h2>ISO 226 Loudness</h2>
<div class='field'>
<label class='switch'><input type='checkbox' id='loud-en'> <span>Enable loudness compensation</span></label>
</div>
<div class='field'>
<label for='loud-ref'><span>Reference level</span><span id='loud-ref-val'>0 dB</span></label>
<input type='range' id='loud-ref' min='0' max='20' step='1' value='0'>
</div>
<div id='loud-msg' class='msg'></div>
</div>
</div>
<div class='card'>
<h2>Tools</h2>
<div class='row'>
<a href='/eq' class='btn btn-primary'>Open EQ &amp; Crossover</a>
<a href='/logs' class='btn btn-secondary'>Open Live Logs</a>
</div>
</div>
</div>
<script>
function setMsg(id,text,cls){
  var el=document.getElementById(id);
  if(!el)return;
  el.textContent=text||'';
  el.className='msg'+(cls?' '+cls:'');
}
async function postSetting(key,value,msgId){
  try{
    var r=await fetch('/api/setting',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:key,value:String(value)})});
    var d=await r.json();
    if(d&&d.ok){setMsg(msgId,'Saved '+key,'ok');}
    else{setMsg(msgId,'Failed to save '+key,'err');}
  }catch(e){
    setMsg(msgId,'Request error','err');
  }
}
async function sendPlayback(action){
  setMsg('playback-msg','Sending '+action+'...','');
  try{
    var r=await fetch('/api/playback',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:action})});
    var d=await r.json();
    setMsg('playback-msg',d&&d.ok?'Command sent':'Command failed',d&&d.ok?'ok':'err');
  }catch(e){
    setMsg('playback-msg','Request error','err');
  }
}
function pick(obj,keys,fallback){
  for(var i=0;i<keys.length;i++){
    var v=obj[keys[i]];
    if(v!==undefined&&v!==null&&v!=='')return String(v);
  }
  return fallback;
}
async function loadStatus(){
  try{
    var r=await fetch('/api/status',{cache:'no-store'});
    var d=await r.json();
    var bar=document.getElementById('status-bar');
    var connected=!!(d.connected||d.streaming||(d.connections&&d.connections>0)||d.playing||d.state==='playing'||d.state==='connected');
    var stateText=pick(d,['state','status'],connected?'Connected':'Idle');
    bar.className='status-bar'+(connected?' ok':'');
    bar.textContent=connected?('Connected: '+stateText):('Idle — '+stateText);
    var name=pick(d,['serverName','server_name','name','device_name'],'');
    if(name)document.getElementById('title').textContent=name;
    document.getElementById('st-state').textContent=stateText;
    document.getElementById('st-client').textContent=(d.connections!==undefined)?String(d.connections)+' connected':pick(d,['client','client_name','peer','ip'],'-');
    var tr=(d.track&&typeof d.track==='object')?d.track:null;
    document.getElementById('st-title').textContent=tr?pick(tr,['title'],'-'):pick(d,['title','track'],'-');
    document.getElementById('st-artist').textContent=tr?pick(tr,['artist','album'],'-'):pick(d,['artist','album'],'-');
    var codec=pick(d,['audioCodec','codec','audio_codec'],'');
    var rateRaw=d.sampleRate||d.sample_rate||d.audio_rate||'';
    var rate=rateRaw?(String(rateRaw)+(String(rateRaw).indexOf('Hz')>=0?'':' Hz')):'';
    var dsp=pick(d,['dsp'],'');
    var audioText=(codec||rate)?(codec+(codec&&rate?' / ':'')+rate):'-';
    if(dsp)audioText+=' ('+dsp+')';
    document.getElementById('st-audio').textContent=audioText;
    var vol=(d.serverVolume!==undefined)?(d.serverVolume+'%'+(d.clientVolume!==undefined?' / '+d.clientVolume+'%':'')):pick(d,['volume','volume_db'],'-');
    document.getElementById('st-vol').textContent=vol;
  }catch(e){
    var b=document.getElementById('status-bar');
    b.className='status-bar err';
    b.textContent='Status unavailable';
  }
}
async function loadSettings(){
  try{
    var r=await fetch('/api/settings',{cache:'no-store'});
    var s=await r.json();
    if(s.server_name)document.getElementById('title').textContent=s.server_name;
    if(s.audio_channel_mode)document.getElementById('ch-mode').value=s.audio_channel_mode;
    document.getElementById('loud-en').checked=s.audio_loudness_enabled==='true';
    var ref=parseInt(s.audio_loudness_ref_db||'0',10);
    if(isNaN(ref))ref=0;
    document.getElementById('loud-ref').value=String(ref);
    document.getElementById('loud-ref-val').textContent=(ref>0?'-':'')+ref+' dB';
  }catch(e){}
}
document.getElementById('ch-mode').onchange=function(){postSetting('audio_channel_mode',this.value,'ch-msg');};
document.getElementById('loud-en').onchange=function(){postSetting('audio_loudness_enabled',this.checked?'true':'false','loud-msg');};
document.getElementById('loud-ref').oninput=function(){var v=parseInt(this.value||'0',10);document.getElementById('loud-ref-val').textContent=(v>0?'-':'')+v+' dB';};
document.getElementById('loud-ref').onchange=function(){postSetting('audio_loudness_ref_db',this.value,'loud-msg');};
loadSettings();
loadStatus();
setInterval(loadStatus,2000);
</script></body></html>"""

        private const val EQ_HTML = """<!DOCTYPE html><html lang='en'><head>
<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
<title>EQ &amp; Crossover</title>
<style>$SHARED_CSS</style>
</head><body><div class='wrap'>
<div class='header'><h1>EQ &amp; Crossover</h1><p>Parametric EQ, REW Import &amp; Bi-Amp DSP</p></div>
<div class='nav'>
<a href='/' class='btn btn-secondary btn-sm'>Dashboard</a>
<a href='/eq' class='btn btn-primary btn-sm'>EQ &amp; Crossover</a>
<a href='/logs' class='btn btn-secondary btn-sm'>Live Logs</a>
</div>
<div class='grid'>
<div class='card'>
<h2>Output &amp; Preamp</h2>
<div class='field'>
<label for='ch-mode'>Channel Mode</label>
<select id='ch-mode'>
<option value='stereo'>Stereo</option>
<option value='mono'>Mono (L+R)</option>
<option value='left'>Left only</option>
<option value='right'>Right only</option>
</select>
</div>
<div class='field'>
<label class='switch'><input type='checkbox' id='eq-en'> <span>Enable Parametric EQ</span></label>
</div>
<div class='field'>
<label for='eq-preamp'><span>Preamp</span><span id='eq-preamp-val'>0 dB</span></label>
<input type='range' id='eq-preamp' min='-24' max='0' step='1' value='0'>
</div>
<div id='out-msg' class='msg'></div>
</div>
<div class='card'>
<h2>Channels: Mute, Invert &amp; Delay</h2>
<div class='row'>
<label class='switch'><input type='checkbox' id='mute-l'> <span>Mute Left</span></label>
<label class='switch'><input type='checkbox' id='mute-r'> <span>Mute Right</span></label>
</div>
<div class='row'>
<label class='switch'><input type='checkbox' id='inv-l'> <span>Invert Left</span></label>
<label class='switch'><input type='checkbox' id='inv-r'> <span>Invert Right</span></label>
</div>
<div class='info-grid'>
<div class='field'><label for='dly-l'>Delay Left (us)</label><input type='number' id='dly-l' min='0' max='2000' step='10' value='0'></div>
<div class='field'><label for='dly-r'>Delay Right (us)</label><input type='number' id='dly-r' min='0' max='2000' step='10' value='0'></div>
</div>
<div id='ch-msg' class='msg'></div>
</div>
<div class='card'>
<h2>Bi-Amp Crossover</h2>
<div class='field'>
<label class='switch'><input type='checkbox' id='xo-en'> <span>Enable Crossover</span></label>
</div>
<div class='info-grid'>
<div class='field'><label for='xo-hz'>Frequency (Hz)</label><input type='number' id='xo-hz' min='800' max='8000' step='10' value='2500'></div>
<div class='field'><label for='xo-slope'>Slope (dB/oct)</label>
<select id='xo-slope'>
<option value='12'>12 dB/oct</option>
<option value='24'>24 dB/oct</option>
<option value='48'>48 dB/oct</option>
</select></div>
</div>
<div class='field'>
<label for='xo-tw'>Tweeter Channel</label>
<select id='xo-tw'>
<option value='right'>Right (Left = Woofer)</option>
<option value='left'>Left (Right = Woofer)</option>
</select>
</div>
<div id='xo-msg' class='msg'></div>
</div>
</div>
<div class='card'>
<h2>Parametric EQ Bands (<span id='band-count'>0</span> / 24)</h2>
<div class='tbl-wrap'>
<table>
<thead><tr><th>On</th><th>Type</th><th>Freq (Hz)</th><th>Gain (dB)</th><th>Q</th><th></th></tr></thead>
<tbody id='eq-body'></tbody>
</table>
</div>
<div class='row'>
<button type='button' class='btn btn-secondary btn-sm' id='add-band'>Add Band</button>
<button type='button' class='btn btn-primary btn-sm' id='save-bands'>Save EQ Bands</button>
<button type='button' class='btn btn-danger btn-sm' id='clear-bands'>Clear All</button>
</div>
<div id='eq-msg' class='msg'></div>
</div>
<div class='card'>
<h2>REW Filter Import</h2>
<div class='field'>
<label for='rew-text'>Paste REW "Generic" filter export text</label>
<textarea id='rew-text' placeholder='Filter  1: ON  PK  Fc  63.0 Hz  Gain  -3.5 dB  Q  2.10'></textarea>
</div>
<div class='row'>
<button type='button' class='btn btn-primary btn-sm' id='import-rew'>Parse &amp; Save REW Filters</button>
</div>
<div id='rew-msg' class='msg'></div>
</div>
</div>
<script>
var MAX_BANDS=24;
var TYPES=['PK','PK_REW','LS','HS','LP','HP','BP','NOTCH'];
var bands=[];

function setMsg(id,text,cls){
  var el=document.getElementById(id);
  if(!el)return;
  el.textContent=text||'';
  el.className='msg'+(cls?' '+cls:'');
}
async function postSetting(key,value,msgId){
  try{
    var r=await fetch('/api/setting',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:key,value:String(value)})});
    var d=await r.json();
    if(d&&d.ok){setMsg(msgId,'Saved '+key,'ok');return true;}
    setMsg(msgId,'Failed to save '+key,'err');
    return false;
  }catch(e){
    setMsg(msgId,'Request error','err');
    return false;
  }
}
function fmtNum(v){
  var r=Math.round(v*100)/100;
  return String(r);
}
function clamp(v,lo,hi){return Math.min(hi,Math.max(lo,v));}
function parseBands(str){
  if(!str||!str.trim())return [];
  var out=[];
  var items=str.split(';');
  for(var i=0;i<items.length&&out.length<MAX_BANDS;i++){
    var p=items[i].trim().split(':');
    if(p.length<4)continue;
    var type=p[0].toUpperCase();
    if(TYPES.indexOf(type)<0)continue;
    var freq=parseFloat(p[1]),gain=parseFloat(p[2]),q=parseFloat(p[3]);
    if(!isFinite(freq)||!isFinite(gain)||!isFinite(q))continue;
    var en=p.length>=5?(parseInt(p[4],10)!==0):true;
    out.push({type:type,freq:clamp(freq,10,20000),gain:clamp(gain,-24,24),q:clamp(q,0.05,50),en:en});
  }
  return out;
}
function serializeBands(list){
  return list.slice(0,MAX_BANDS).map(function(b){
    var type=TYPES.indexOf(b.type)>=0?b.type:'PK';
    return type+':'+fmtNum(clamp(b.freq,10,20000))+':'+fmtNum(clamp(b.gain,-24,24))+':'+fmtNum(clamp(b.q,0.05,50))+':'+(b.en?1:0);
  }).join(';');
}
function parseRew(text){
  var re=/Filter\s+\d+\s*:\s*(ON|OFF)\s+(PK|LS|HS|LP|HP|NO|NOTCH|BP)\s+Fc\s+([\d.+-]+)\s*Hz(?:\s+Gain\s+([\d.+-]+)\s*dB)?(?:\s+Q\s+([\d.+-]+))?/i;
  var lines=text.split(/\r?\n/);
  var out=[];
  for(var i=0;i<lines.length&&out.length<MAX_BANDS;i++){
    var m=re.exec(lines[i]);
    if(!m)continue;
    if(m[1].toUpperCase()!=='ON')continue;
    var raw=m[2].toUpperCase();
    var type=raw==='PK'?'PK_REW':(raw==='NO'?'NOTCH':raw);
    var freq=parseFloat(m[3]);
    if(!isFinite(freq))continue;
    var gain=m[4]!==undefined?parseFloat(m[4]):0;
    var q=m[5]!==undefined?parseFloat(m[5]):0.707;
    if(!isFinite(gain))gain=0;
    if(!isFinite(q))q=0.707;
    out.push({type:type,freq:clamp(freq,10,20000),gain:clamp(gain,-24,24),q:clamp(q,0.05,50),en:true});
  }
  return out;
}
function renderBands(){
  var body=document.getElementById('eq-body');
  body.textContent='';
  document.getElementById('band-count').textContent=String(bands.length);
  bands.forEach(function(b,idx){
    var tr=document.createElement('tr');
    var tdEn=document.createElement('td');
    var cb=document.createElement('input');
    cb.type='checkbox';cb.checked=!!b.en;
    cb.onchange=function(){b.en=cb.checked;};
    tdEn.appendChild(cb);
    tr.appendChild(tdEn);

    var tdType=document.createElement('td');
    var sel=document.createElement('select');
    TYPES.forEach(function(t){
      var o=document.createElement('option');
      o.value=t;o.textContent=t;
      if(t===b.type)o.selected=true;
      sel.appendChild(o);
    });
    sel.onchange=function(){b.type=sel.value;};
    tdType.appendChild(sel);
    tr.appendChild(tdType);

    var tdFreq=document.createElement('td');
    var inF=document.createElement('input');
    inF.type='number';inF.min='10';inF.max='20000';inF.step='1';inF.value=fmtNum(b.freq);
    inF.onchange=function(){var v=parseFloat(inF.value);if(isFinite(v))b.freq=clamp(v,10,20000);inF.value=fmtNum(b.freq);};
    tdFreq.appendChild(inF);
    tr.appendChild(tdFreq);

    var tdGain=document.createElement('td');
    var inG=document.createElement('input');
    inG.type='number';inG.min='-24';inG.max='24';inG.step='0.1';inG.value=fmtNum(b.gain);
    inG.onchange=function(){var v=parseFloat(inG.value);if(isFinite(v))b.gain=clamp(v,-24,24);inG.value=fmtNum(b.gain);};
    tdGain.appendChild(inG);
    tr.appendChild(tdGain);

    var tdQ=document.createElement('td');
    var inQ=document.createElement('input');
    inQ.type='number';inQ.min='0.05';inQ.max='50';inQ.step='0.05';inQ.value=fmtNum(b.q);
    inQ.onchange=function(){var v=parseFloat(inQ.value);if(isFinite(v))b.q=clamp(v,0.05,50);inQ.value=fmtNum(b.q);};
    tdQ.appendChild(inQ);
    tr.appendChild(tdQ);

    var tdDel=document.createElement('td');
    var del=document.createElement('button');
    del.type='button';del.className='btn btn-danger btn-sm';del.textContent='Delete';
    del.onclick=function(){bands.splice(idx,1);renderBands();};
    tdDel.appendChild(del);
    tr.appendChild(tdDel);

    body.appendChild(tr);
  });
}
async function loadSettings(){
  try{
    var r=await fetch('/api/settings',{cache:'no-store'});
    var s=await r.json();
    if(s.audio_channel_mode)document.getElementById('ch-mode').value=s.audio_channel_mode;
    document.getElementById('eq-en').checked=s.audio_eq_enabled==='true';
    var pa=parseInt(s.audio_eq_preamp_db||'0',10);if(isNaN(pa))pa=0;
    document.getElementById('eq-preamp').value=String(pa);
    document.getElementById('eq-preamp-val').textContent=pa+' dB';
    document.getElementById('mute-l').checked=s.audio_mute_left==='true';
    document.getElementById('mute-r').checked=s.audio_mute_right==='true';
    document.getElementById('inv-l').checked=s.audio_invert_left==='true';
    document.getElementById('inv-r').checked=s.audio_invert_right==='true';
    document.getElementById('dly-l').value=s.audio_delay_left_us||'0';
    document.getElementById('dly-r').value=s.audio_delay_right_us||'0';
    document.getElementById('xo-en').checked=s.audio_xover_enabled==='true';
    document.getElementById('xo-hz').value=s.audio_xover_hz||'2500';
    document.getElementById('xo-slope').value=s.audio_xover_slope_db||'24';
    document.getElementById('xo-tw').value=s.audio_xover_tweeter||'right';
    bands=parseBands(s.audio_eq_bands||'');
    renderBands();
  }catch(e){
    setMsg('eq-msg','Failed to load settings','err');
  }
}
document.getElementById('ch-mode').onchange=function(){postSetting('audio_channel_mode',this.value,'out-msg');};
document.getElementById('eq-en').onchange=function(){postSetting('audio_eq_enabled',this.checked?'true':'false','out-msg');};
document.getElementById('eq-preamp').oninput=function(){document.getElementById('eq-preamp-val').textContent=this.value+' dB';};
document.getElementById('eq-preamp').onchange=function(){postSetting('audio_eq_preamp_db',this.value,'out-msg');};
document.getElementById('mute-l').onchange=function(){postSetting('audio_mute_left',this.checked?'true':'false','ch-msg');};
document.getElementById('mute-r').onchange=function(){postSetting('audio_mute_right',this.checked?'true':'false','ch-msg');};
document.getElementById('inv-l').onchange=function(){postSetting('audio_invert_left',this.checked?'true':'false','ch-msg');};
document.getElementById('inv-r').onchange=function(){postSetting('audio_invert_right',this.checked?'true':'false','ch-msg');};
document.getElementById('dly-l').onchange=function(){postSetting('audio_delay_left_us',clamp(parseInt(this.value,10)||0,0,2000),'ch-msg');};
document.getElementById('dly-r').onchange=function(){postSetting('audio_delay_right_us',clamp(parseInt(this.value,10)||0,0,2000),'ch-msg');};
document.getElementById('xo-en').onchange=function(){postSetting('audio_xover_enabled',this.checked?'true':'false','xo-msg');};
document.getElementById('xo-hz').onchange=function(){postSetting('audio_xover_hz',clamp(parseInt(this.value,10)||2500,800,8000),'xo-msg');};
document.getElementById('xo-slope').onchange=function(){postSetting('audio_xover_slope_db',this.value,'xo-msg');};
document.getElementById('xo-tw').onchange=function(){postSetting('audio_xover_tweeter',this.value,'xo-msg');};
document.getElementById('add-band').onclick=function(){
  if(bands.length>=MAX_BANDS){setMsg('eq-msg','Maximum 24 bands reached','err');return;}
  bands.push({type:'PK',freq:1000,gain:0,q:1.0,en:true});
  renderBands();
};
document.getElementById('clear-bands').onclick=function(){
  bands=[];
  renderBands();
  setMsg('eq-msg','Cleared locally — click Save EQ Bands to apply','');
};
document.getElementById('save-bands').onclick=function(){
  postSetting('audio_eq_bands',serializeBands(bands),'eq-msg');
};
document.getElementById('import-rew').onclick=async function(){
  var parsed=parseRew(document.getElementById('rew-text').value);
  if(!parsed.length){setMsg('rew-msg','No active REW filters found','err');return;}
  bands=parsed;
  renderBands();
  var ok=await postSetting('audio_eq_bands',serializeBands(bands),'rew-msg');
  if(ok)setMsg('rew-msg','Imported & saved '+parsed.length+' filter(s)','ok');
};
loadSettings();
</script></body></html>"""

        private const val LOGS_HTML = """<!DOCTYPE html><html lang='en'><head>
<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
<title>Live Logs</title>
<style>
$SHARED_CSS
html,body{height:100%}
body{display:flex;flex-direction:column}
.logs-shell{max-width:1100px;width:100%;margin:0 auto;display:flex;flex-direction:column;flex:1;min-height:0}
#log{flex:1;min-height:320px;overflow:auto;background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:12px;font:12px/1.45 ui-monospace,Menlo,Consolas,monospace;white-space:pre-wrap;overflow-wrap:anywhere;color:var(--text)}
</style>
</head><body><div class='logs-shell'>
<div class='header'><h1>Live Logs</h1><p>Polling /api/logs every 2 seconds</p></div>
<div class='nav'>
<a href='/' class='btn btn-secondary btn-sm'>Dashboard</a>
<a href='/eq' class='btn btn-secondary btn-sm'>EQ &amp; Crossover</a>
<a href='/logs' class='btn btn-primary btn-sm'>Live Logs</a>
</div>
<div class='card' style='padding:12px 16px'>
<div class='row' style='margin:0;justify-content:space-between'>
<label class='switch'><input type='checkbox' id='autoscroll' checked> <span>Auto-scroll</span></label>
<div class='row' style='margin:0'>
<span id='log-state' class='msg' style='margin:0'>Connecting...</span>
<button type='button' class='btn btn-secondary btn-sm' id='refresh'>Refresh</button>
</div>
</div>
</div>
<pre id='log' role='log' aria-live='off'></pre>
</div>
<script>
var logEl=document.getElementById('log');
var stateEl=document.getElementById('log-state');
var autoEl=document.getElementById('autoscroll');

async function pollLogs(){
  try{
    var r=await fetch('/api/logs',{cache:'no-store'});
    if(!r.ok)throw new Error('HTTP '+r.status);
    var text=await r.text();
    var wasAtBottom=logEl.scrollTop+logEl.clientHeight>=logEl.scrollHeight-40;
    logEl.textContent=text;
    if(autoEl.checked&&wasAtBottom){
      logEl.scrollTop=logEl.scrollHeight;
    }else if(autoEl.checked&&logEl.scrollTop===0){
      logEl.scrollTop=logEl.scrollHeight;
    }
    stateEl.textContent='Updated '+new Date().toLocaleTimeString();
    stateEl.className='msg ok';
  }catch(e){
    stateEl.textContent='Error fetching logs';
    stateEl.className='msg err';
  }
}
document.getElementById('refresh').onclick=pollLogs;
pollLogs();
setInterval(pollLogs,2000);
</script></body></html>"""
    }
}
