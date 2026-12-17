package app.capsule.android

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.util.Base64
import androidx.compose.runtime.mutableStateOf
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.InetAddress
import java.net.ServerSocket
import java.net.URL
import java.net.URLDecoder
import java.net.URLEncoder
import java.security.MessageDigest
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

/**
 * The Capsule account (Google, through Firebase) and what it keeps: every game's save and the bank, in step with the
 * iPhone app (App/Online/CloudSync.swift) and the PC (windows/launcher/cloud.go) - the same files, pieces and rules.
 * A save goes by its game: "rom:" + the ROM's CRC32, the same on every device whatever the file is called. The bank
 * is the "#banque" file ({entries, removed}): merged both ways, nothing lost.
 *
 * users/UID/files/ID describes a file (name, SHA-256, size, pieces, version), users/UID/chunks/ID_VERSION_N holds its
 * bytes in base64 pieces. The hash each save had at the last sync says which side changed since: one side only, it goes
 * to the other; both, the one written last stays and the other is kept in backups/cloud. Blocking: never on the UI thread.
 */
object Cloud {
    private const val API_KEY = "AIzaSyDcwS9Uahx5i8XaUzHmQy2J7dHZbHAj694" // the web app's (public: Firestore's rules guard the data)
    private const val PROJECT = "capsule-bbb39"
    private const val REFERER = "https://louislovni.github.io/"
    private const val CHUNK = 600_000
    private const val BANK = "#banque"

    /** Signing in needs Google's "Desktop app" client, set at build time; without it the build has no cloud. */
    val enabled: Boolean get() = BuildConfig.GOOGLE_CLIENT_ID.isNotEmpty()

    private fun store(context: Context) = context.getSharedPreferences("capsule_cloud", Context.MODE_PRIVATE)

    /** The signed-in account's e-mail, or null. */
    fun email(context: Context): String? = store(context).getString("email", null)?.takeIf { refreshToken(context) != null }
    private fun refreshToken(context: Context): String? = store(context).getString("refresh", null)
    fun lastSync(context: Context): Long = store(context).getLong("lastSync", 0L)

    fun signOut(context: Context) {
        // The saves stay this account's (compte-actif.txt): the next account to sign in puts them away first.
        store(context).edit().clear().apply()
    }

    /**
     * Each account keeps its own saves, save states, bank and sync record on this phone, as on the PC: the folders of
     * the account signed in before are put away in comptes/UID/ and [uid]'s come back (or empty ones, which the sync
     * fills from its cloud). Otherwise the first account's saves went up into the second account's cloud. The account
     * the folders belong to: compte-actif.txt (set by the first sync after this version, the account signed in then).
     * Under the sync's lock, so never in the middle of a sync. False: a folder couldn't move (nothing synced then).
     */
    fun useAccountFolders(context: Context, uid: String): Boolean = synchronized(lock) {
        val base = context.filesDir
        val ownerFile = File(base, "compte-actif.txt")
        val owner = runCatching { ownerFile.readText().trim() }.getOrDefault("")
        if (owner.isEmpty() || owner == uid) {
            if (owner.isEmpty()) ownerFile.writeText(uid)
            return@synchronized true
        }
        for (sub in listOf("saves", "states", "Bank", "cloud.json")) {
            val live = File(base, sub)
            val away = File(base, "comptes/$owner/$sub")
            away.parentFile?.mkdirs()
            if (away.exists()) away.renameTo(File(away.path + "-" + System.currentTimeMillis())) // left over: kept beside
            if (live.exists() && !live.renameTo(away)) return@synchronized false
            val back = File(base, "comptes/$uid/$sub")
            if (back.exists()) { if (!back.renameTo(live)) return@synchronized false }
            else if (sub != "cloud.json") live.mkdirs()
        }
        ownerFile.writeText(uid)
        BankStore.get(context).reload()
        true
    }

    // ---- Sign-in: Google's flow for installed apps (the browser, a one-time local address, PKCE)

    @Volatile private var signingIn: Thread? = null

    /**
     * Opens Google's sign-in in the browser and waits (up to 5 minutes, on its own thread) for the answer on a
     * local address; then signs in to Firebase. [done] gets the e-mail, or an error message, on that thread.
     */
    fun signIn(context: Context, done: (email: String?, error: String?) -> Unit) {
        signingIn?.interrupt()
        val app = context.applicationContext
        val server = ServerSocket(0, 16, InetAddress.getByName("127.0.0.1")).apply { soTimeout = 5 * 60_000 }
        val redirect = "http://127.0.0.1:${server.localPort}"
        val verifier = random(48)
        val challenge = Base64.encodeToString(MessageDigest.getInstance("SHA-256").digest(verifier.toByteArray()),
            Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        val state = random(16)
        val auth = "https://accounts.google.com/o/oauth2/v2/auth?" + form(
            "client_id" to BuildConfig.GOOGLE_CLIENT_ID,
            "redirect_uri" to redirect,
            "response_type" to "code",
            "scope" to "openid email profile",
            "code_challenge" to challenge,
            "code_challenge_method" to "S256",
            "state" to state,
            "prompt" to "select_account",
        )
        // While the browser is in front, Android may freeze Capsule (in the background): a short foreground service
        // keeps it awake, so its local address answers when Google sends the browser back.
        SignInService.start(app)
        signingIn = Thread {
            try {
                val code = server.use { awaitCode(it, state, app.packageName) }
                val tokens = postForm("https://oauth2.googleapis.com/token", form(
                    "code" to code,
                    "client_id" to BuildConfig.GOOGLE_CLIENT_ID,
                    "client_secret" to BuildConfig.GOOGLE_CLIENT_SECRET,
                    "redirect_uri" to redirect,
                    "grant_type" to "authorization_code",
                    "code_verifier" to verifier,
                ))
                val googleId = tokens.optString("id_token").ifEmpty { throw IllegalStateException("Google n'a pas renvoyé d'identité") }
                val body = JSONObject()
                    .put("postBody", "id_token=$googleId&providerId=google.com")
                    .put("requestUri", "http://localhost")
                    .put("returnSecureToken", true)
                    .put("returnIdpCredential", true)
                val user = postJson("https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=$API_KEY", body)
                store(app).edit()
                    .putString("uid", user.getString("localId"))
                    .putString("email", user.optString("email"))
                    .putString("refresh", user.getString("refreshToken"))
                    .apply()
                idToken = user.getString("idToken")
                idTokenUntil = System.currentTimeMillis() + 50 * 60_000
                useAccountFolders(app, user.getString("localId")) // another account's saves put away at once
                done(user.optString("email"), null)
            } catch (e: Exception) {
                runCatching { server.close() }
                done(null, e.message ?: e.toString())
            } finally {
                SignInService.stop(app)
            }
        }.apply { isDaemon = true; start() }
        // In a tab over Capsule (Chrome's custom tab), else the browser.
        val uri = Uri.parse(auth)
        val opened = runCatching {
            androidx.browser.customtabs.CustomTabsIntent.Builder()
                .setDefaultColorSchemeParams(androidx.browser.customtabs.CustomTabColorSchemeParams.Builder()
                    .setToolbarColor(0xFF0B0A09.toInt()).build())
                .setShowTitle(true)
                .build().apply { intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK) }
                .launchUrl(context, uri)
        }.isSuccess
        if (!opened) app.startActivity(Intent(Intent.ACTION_VIEW, uri).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    /** The browser's requests on the local address, each on its own (a browser opens a few at once, some of which
     * never ask anything): the code, after a page that says so and leads back to the app. */
    private fun awaitCode(server: ServerSocket, state: String, pkg: String): String {
        val result = java.util.concurrent.LinkedBlockingQueue<Result<String>>()
        val acceptor = Thread {
            while (!server.isClosed) {
                val socket = try { server.accept() } catch (e: Exception) {
                    result.offer(Result.failure(IllegalStateException("délai dépassé")))
                    break
                }
                Thread { handle(socket, state, pkg)?.let { result.offer(it) } }.apply { isDaemon = true; start() }
            }
        }.apply { isDaemon = true; start() }
        try {
            val r = result.poll(5, java.util.concurrent.TimeUnit.MINUTES) ?: throw IllegalStateException("délai dépassé")
            return r.getOrThrow()
        } finally {
            acceptor.interrupt()
        }
    }

    /** One request: null when it isn't Google's answer (a favicon, an empty connection). */
    private fun handle(socket: java.net.Socket, state: String, pkg: String): Result<String>? = socket.use {
        runCatching { it.soTimeout = 10_000 }
        val line = runCatching { it.getInputStream().bufferedReader().readLine() }.getOrNull() ?: return@use null
        val path = line.split(' ').getOrNull(1) ?: return@use null
        val query = path.substringAfter('?', "")
        val params = query.split('&').filter { '=' in it }.associate {
            URLDecoder.decode(it.substringBefore('='), "UTF-8") to URLDecoder.decode(it.substringAfter('='), "UTF-8")
        }
        val ok = params["state"] == state && !params["code"].isNullOrEmpty()
        val answer = ok || params.containsKey("error")
        val back = "intent:#Intent;action=android.intent.action.MAIN;category=android.intent.category.LAUNCHER;package=$pkg;end"
        val page = when {
            ok -> page("C'est bon !", "Tu es connecté à Capsule.", back, auto = true)
            answer -> page("La connexion n'a pas abouti", "Réessaie depuis Capsule.", back, auto = false)
            else -> ""
        }
        val bytes = page.toByteArray()
        runCatching {
            it.getOutputStream().apply {
                val status = if (answer) "200 OK" else "404 Not Found"
                write("HTTP/1.1 $status\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: ${bytes.size}\r\nConnection: close\r\n\r\n".toByteArray())
                write(bytes)
                flush()
            }
        }
        when {
            ok -> Result.success(params.getValue("code"))
            params.containsKey("error") -> Result.failure(IllegalStateException("connexion refusée (${params["error"]})"))
            else -> null
        }
    }

    private fun page(title: String, text: String, back: String, auto: Boolean) = """<!DOCTYPE html><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Capsule</title><body style="font-family:sans-serif;background:#0b0a09;color:#f4efe9;text-align:center;padding:60px 20px">
<h1 style="font-weight:900;letter-spacing:-1px">$title</h1><p style="opacity:.7">$text</p>
<p><a href="$back" style="display:inline-block;background:#f5854a;color:#fff;padding:14px 26px;border-radius:999px;text-decoration:none;font-weight:bold">Revenir à Capsule</a></p>
${if (auto) "<script>setTimeout(function(){location.href='$back'},400)</script>" else ""}"""

    private fun random(n: Int): String {
        val b = ByteArray(n).also { SecureRandom().nextBytes(it) }
        return Base64.encodeToString(b, Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP).take(n)
    }

    // ---- Tokens

    @Volatile private var idToken: String? = null
    @Volatile private var idTokenUntil = 0L

    private fun token(context: Context): String {
        idToken?.takeIf { System.currentTimeMillis() < idTokenUntil }?.let { return it }
        val refresh = refreshToken(context) ?: throw IllegalStateException("pas connecté")
        val out = postForm("https://securetoken.googleapis.com/v1/token?key=$API_KEY",
            form("grant_type" to "refresh_token", "refresh_token" to refresh))
        out.optString("refresh_token").takeIf { it.isNotEmpty() && it != refresh }?.let {
            store(context).edit().putString("refresh", it).apply()
        }
        idToken = out.getString("id_token")
        idTokenUntil = System.currentTimeMillis() + 50 * 60_000
        return idToken!!
    }

    // ---- HTTP

    class ApiError(val status: Int, message: String) : Exception("serveur $status : $message")

    private fun form(vararg pairs: Pair<String, String>) =
        pairs.joinToString("&") { URLEncoder.encode(it.first, "UTF-8") + "=" + URLEncoder.encode(it.second, "UTF-8") }

    private fun call(method: String, url: String, body: String?, contentType: String?, bearer: String? = null): String {
        val conn = (URL(url).openConnection() as HttpURLConnection).apply {
            requestMethod = method
            connectTimeout = 15_000
            readTimeout = 60_000
            setRequestProperty("Referer", REFERER)
            bearer?.let { setRequestProperty("Authorization", "Bearer $it") }
            if (body != null) {
                doOutput = true
                setRequestProperty("Content-Type", contentType)
            }
        }
        // HttpURLConnection has no PATCH: Firestore takes the method from this header.
        if (method == "PATCH") {
            conn.requestMethod = "POST"
            conn.setRequestProperty("X-HTTP-Method-Override", "PATCH")
        }
        try {
            body?.let { b -> conn.outputStream.use { it.write(b.toByteArray()) } }
            val status = conn.responseCode
            val text = (if (status >= 300) conn.errorStream else conn.inputStream)?.use { it.readBytes().toString(Charsets.UTF_8) } ?: ""
            if (status >= 300) {
                val message = runCatching {
                    val e = JSONObject(text).opt("error")
                    if (e is JSONObject) e.optString("message") else e.toString()
                }.getOrDefault(text.take(200))
                throw ApiError(status, message)
            }
            return text
        } finally {
            conn.disconnect()
        }
    }

    private fun postForm(url: String, body: String) = JSONObject(call("POST", url, body, "application/x-www-form-urlencoded"))
    private fun postJson(url: String, body: JSONObject) = JSONObject(call("POST", url, body.toString(), "application/json"))

    // ---- Firestore (REST)

    private class Doc(val id: String, val fields: JSONObject) {
        fun str(key: String): String? = fields.optJSONObject(key)?.optString("stringValue")?.takeIf { fields.optJSONObject(key)!!.has("stringValue") }
        fun int(key: String): Int = fields.optJSONObject(key)?.optString("integerValue")?.toIntOrNull() ?: 0
        fun time(key: String): Long = fields.optJSONObject(key)?.optString("timestampValue")?.let(::parseTime) ?: 0L
    }

    private class Store(val context: Context, uid: String) {
        val root = "https://firestore.googleapis.com/v1/projects/$PROJECT/databases/(default)/documents/users/$uid/"

        fun request(method: String, path: String, body: JSONObject? = null): String =
            call(method, root + path, body?.toString(), "application/json", token(context))

        fun list(collection: String): List<Doc> {
            val docs = mutableListOf<Doc>()
            var page = ""
            do {
                val out = JSONObject(request("GET", "$collection?pageSize=300" + if (page.isNotEmpty()) "&pageToken=$page" else ""))
                val arr = out.optJSONArray("documents") ?: JSONArray()
                for (i in 0 until arr.length()) docs += toDoc(arr.getJSONObject(i))
                page = out.optString("nextPageToken")
            } while (page.isNotEmpty())
            return docs
        }

        fun get(path: String): Doc? = try {
            toDoc(JSONObject(request("GET", path)))
        } catch (e: ApiError) {
            if (e.status == 404) null else throw e
        }

        fun set(path: String, fields: JSONObject) {
            request("PATCH", path, JSONObject().put("fields", fields))
        }

        fun delete(path: String) {
            request("DELETE", path)
        }

        private fun toDoc(o: JSONObject) = Doc(o.getString("name").substringAfterLast('/'), o.optJSONObject("fields") ?: JSONObject())
    }

    // ---- Firestore for the online part (Friends.kt): documents anywhere in the database, as the signed-in player

    /** The signed-in player's id, or null. */
    fun uid(context: Context): String? = store(context).getString("uid", null)?.takeIf { refreshToken(context) != null }

    private const val DOCS = "https://firestore.googleapis.com/v1/projects/$PROJECT/databases/(default)/documents"

    /** A document's fields, or null when it isn't there. Blocking. */
    fun fsGet(context: Context, path: String): JSONObject? = try {
        JSONObject(call("GET", "$DOCS/$path", null, null, token(context))).optJSONObject("fields") ?: JSONObject()
    } catch (e: ApiError) {
        if (e.status == 404) null else throw e
    }

    /** Makes a document (an id of its own when [id] is null): its id, or null when one with [id] is there already. */
    fun fsCreate(context: Context, collection: String, id: String?, fields: JSONObject): String? = try {
        val url = "$DOCS/$collection" + (id?.let { "?documentId=" + URLEncoder.encode(it, "UTF-8") } ?: "")
        JSONObject(call("POST", url, JSONObject().put("fields", fields).toString(), "application/json", token(context)))
            .getString("name").substringAfterLast('/')
    } catch (e: ApiError) {
        if (e.status == 409) null else throw e
    }

    /** Writes [fields] into a document: these fields only ([mask]), or the whole document when [mask] is null. */
    fun fsPatch(context: Context, path: String, fields: JSONObject, mask: List<String>? = null) {
        val query = mask?.joinToString("&") { "updateMask.fieldPaths=" + URLEncoder.encode(it, "UTF-8") }?.let { "?$it" } ?: ""
        call("PATCH", "$DOCS/$path$query", JSONObject().put("fields", fields).toString(), "application/json", token(context))
    }

    fun fsDelete(context: Context, path: String) {
        runCatching { call("DELETE", "$DOCS/$path", null, null, token(context)) }
    }

    /** The documents of [collection] whose array [field] holds [value]: (id, fields). */
    fun fsArrayContains(context: Context, collection: String, field: String, value: String): List<Pair<String, JSONObject>> {
        val body = JSONObject().put("structuredQuery", JSONObject()
            .put("from", JSONArray().put(JSONObject().put("collectionId", collection)))
            .put("where", JSONObject().put("fieldFilter", JSONObject()
                .put("field", JSONObject().put("fieldPath", field)).put("op", "ARRAY_CONTAINS").put("value", sv(value))))
            .put("limit", 100))
        val rows = JSONArray(call("POST", "$DOCS:runQuery", body.toString(), "application/json", token(context)))
        val out = ArrayList<Pair<String, JSONObject>>()
        for (i in 0 until rows.length()) {
            val d = rows.getJSONObject(i).optJSONObject("document") ?: continue
            out += d.getString("name").substringAfterLast('/') to (d.optJSONObject("fields") ?: JSONObject())
        }
        return out
    }

    fun stampNow(): String = now()
    fun stampAt(millis: Long): String = stamp(millis)
    fun timeOf(s: String): Long = parseTime(s)

    private fun sv(s: String) = JSONObject().put("stringValue", s)
    private fun iv(n: Int) = JSONObject().put("integerValue", n.toString())

    private fun hash(data: ByteArray) = MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }
    private fun fileId(name: String) = hash(name.toByteArray()).take(32)

    /** The save's hash without mGBA's 16-byte clock footer (a save chip is a multiple of 512 bytes; the footer is
     * what's past the last whole 512). It moves with the clock alone, and the PC's core writes none: two saves with
     * the same core are the same save. */
    private fun coreHash(data: ByteArray): String {
        val n = data.size - data.size % 512
        return if (n == 0) hash(data) else hash(data.copyOf(n))
    }

    private fun stamp(millis: Long): String =
        SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSS'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }.format(Date(millis))

    private fun parseTime(s: String): Long = runCatching {
        val trimmed = s.replace(Regex("\\.(\\d{3})\\d*Z$"), ".$1Z").let { if ('.' in it) it else it.replace("Z", ".000Z") }
        SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSS'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }.parse(trimmed)!!.time
    }.getOrDefault(0L)

    private fun now(): String =
        SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSS'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }.format(Date())

    /** [modified]: when the save was written here (conflicts go by it, not by when it was uploaded). */
    private fun Store.upload(name: String, data: ByteArray, sum: String, modified: Long, file: String = "") {
        val id = fileId(name)
        val text = Base64.encodeToString(data, Base64.NO_WRAP)
        val version = sum.take(12)
        val inStore = FileStore.put(context, id, version, data)
        val pieces = if (inStore) emptyList() else text.chunked(CHUNK).ifEmpty { listOf("") }
        pieces.forEachIndexed { i, piece -> set("chunks/${id}_${version}_$i", JSONObject().put("data", sv(piece))) }
        val old = get("files/$id")
        set("files/$id", JSONObject()
            .put("name", sv(name))
            .put("file", sv(file))
            .put("hash", sv(sum))
            .put("core", sv(coreHash(data)))
            .put("modifiedAt", JSONObject().put("timestampValue", stamp(modified)))
            .put("size", iv(data.size))
            .put("chunks", iv(pieces.size))
            .put("store", sv(if (inStore) FileStore.NAME else "firestore"))
            .put("version", sv(version))
            .put("updatedAt", JSONObject().put("timestampValue", now()))
            .put("device", sv("Android " + android.os.Build.MODEL)))
        val oldVersion = old?.str("version")
        if (old != null && !oldVersion.isNullOrEmpty() && oldVersion != version) {
            // The version replaced goes into the game's cloud history (its pieces kept), for every device's history
            // ([syncHistory]); one that can't be kept is deleted as before.
            val entry = JSONObject(old.fields.toString()).put("fileId", sv(id))
            if (runCatching { set("history/${id}_$oldVersion", entry) }.isFailure) dropPieces(id, old)
        }
    }

    /** A cloud file and its pieces (an old name-keyed copy, once moved to its game's key). */
    private fun Store.remove(d: Doc) {
        dropPieces(d.id, d)
        delete("files/${d.id}")
    }

    /** A version's bytes, wherever its description says they are (the file store, or Firestore's pieces). */
    private fun Store.dropPieces(fileId: String, d: Doc) {
        val version = d.str("version")
        if (version.isNullOrEmpty()) return
        if (d.str("store") == FileStore.NAME) FileStore.delete(context, fileId, version)
        else for (i in 0 until d.int("chunks")) runCatching { delete("chunks/${fileId}_${version}_$i") }
    }

    private fun Store.download(d: Doc, fileId: String = d.id): ByteArray {
        val version = d.str("version") ?: throw IllegalStateException("fichier incomplet dans le cloud")
        val sum = d.str("hash") ?: throw IllegalStateException("fichier incomplet dans le cloud")
        if (d.str("store") == FileStore.NAME) {
            val data = FileStore.get(context, fileId, version)
            if (hash(data) != sum) throw IllegalStateException("fichier abîmé dans le cloud")
            return data
        }
        val text = StringBuilder()
        for (i in 0 until d.int("chunks")) {
            text.append(get("chunks/${fileId}_${version}_$i")?.str("data") ?: throw IllegalStateException("morceau manquant dans le cloud"))
        }
        val data = Base64.decode(text.toString(), Base64.DEFAULT)
        if (hash(data) != sum) throw IllegalStateException("fichier abîmé dans le cloud")
        return data
    }


    /**
     * The save files' bytes in the relay's file store (Cloudflare R2: relay/src/index.js, /s/), under the signed-in
     * account; the descriptions stay in Firestore. With no storage there, the bytes go to Firestore in pieces as
     * before, and those are still read: a description says where its bytes are ("store").
     */
    private object FileStore {
        const val NAME = "r2"
        /** After a "no storage" answer, Firestore's pieces for a while instead of asking for every file. */
        @Volatile private var offUntil = 0L

        private fun open(context: Context, method: String, id: String, version: String): HttpURLConnection =
            (URL(Relay.BASE.trimEnd('/') + "/s/${id}_$version").openConnection() as HttpURLConnection).apply {
                requestMethod = method
                connectTimeout = 15_000
                readTimeout = 120_000
                setRequestProperty("Authorization", "Bearer ${token(context)}")
            }

        /** True once the bytes are stored; false sends them to Firestore. */
        fun put(context: Context, id: String, version: String, data: ByteArray): Boolean {
            if (System.currentTimeMillis() < offUntil) return false
            return runCatching {
                val conn = open(context, "PUT", id, version)
                try {
                    conn.doOutput = true
                    conn.setFixedLengthStreamingMode(data.size)
                    conn.setRequestProperty("Content-Type", "application/octet-stream")
                    conn.outputStream.use { it.write(data) }
                    val status = conn.responseCode
                    if (status == 503 || status == 404) offUntil = System.currentTimeMillis() + 30 * 60_000L
                    status in 200..299
                } finally {
                    conn.disconnect()
                }
            }.getOrDefault(false)
        }

        fun get(context: Context, id: String, version: String): ByteArray {
            val conn = open(context, "GET", id, version)
            try {
                if (conn.responseCode != 200) throw IllegalStateException("fichier manquant dans le cloud")
                return conn.inputStream.use { it.readBytes() }
            } finally {
                conn.disconnect()
            }
        }

        fun delete(context: Context, id: String, version: String) {
            runCatching {
                val conn = open(context, "DELETE", id, version)
                try { conn.responseCode } finally { conn.disconnect() }
            }
        }
    }

    // ---- The sync

    /** The library's cloud line: Compose state, set from the sync thread. */
    data class Status(val syncing: Boolean = false, val last: Long = 0L, val message: String? = null, val failed: Boolean = false)

    val status = mutableStateOf(Status())

    private val lock = Any()

    @Volatile var busy = false
        private set

    /** Blocks until no sync runs (at most [timeoutMs]): a save being written mustn't meet a game or a PC opening on it. */
    fun awaitIdle(timeoutMs: Long = 20_000) {
        val end = System.currentTimeMillis() + timeoutMs
        while (busy && System.currentTimeMillis() < end) Thread.sleep(50)
    }

    /** Every game's save and the bank, with the account. Blocking; nothing when not signed in. */
    fun sync(context: Context) {
        if (!enabled) return
        val uid = store(context).getString("uid", null) ?: return
        if (refreshToken(context) == null) return
        synchronized(lock) {
            busy = true
            status.value = status.value.copy(syncing = true)
            try {
                if (!useAccountFolders(context, uid))
                    throw IllegalStateException("Les sauvegardes de l'autre compte n'ont pas pu être mises de côté : rien n'est synchronisé.")
                val message = syncLocked(context, uid)
                store(context).edit().putLong("lastSync", System.currentTimeMillis()).apply()
                status.value = Status(last = System.currentTimeMillis(), message = message)
            } catch (e: Exception) {
                status.value = Status(last = lastSync(context), message = e.message ?: e.toString(), failed = true)
            } finally {
                busy = false
            }
        }
    }

    private fun syncLocked(context: Context, uid: String): String {
        val library = GameLibrary(context)
        val bank = BankStore.get(context)
        val manifestFile = File(context.filesDir, "cloud.json")
        val manifest = runCatching { JSONObject(manifestFile.readText()) }.getOrDefault(JSONObject())
        val s = Store(context, uid)
        val docs = s.list("files")
        val cloud = HashMap<String, Doc>()
        for (d in docs) {
            val name = d.str("name") ?: continue
            val prev = cloud[name]
            if (prev == null || d.time("updatedAt") > prev.time("updatedAt")) cloud[name] = d
        }
        var received = 0
        var sent = 0
        var conflicts = 0
        var firstError: String? = null
        val taken = HashSet<String>()
        for (game in library.games()) {
            val fileName = game.id + ".sav"
            val file = library.saveFile(game)
            // A 3DS game: keyed by its title ID (not hashed: gigabytes), its .sav the bridge's pack of Azahar's folder
            val key = (if (game.is3DS) GameLibrary.threeDSTitle(game.file)?.let { "rom:3DS$it" }
                       else runCatching { "rom:" + library.crc32(game) }.getOrNull())?.takeIf { taken.add(it) } ?: continue
            try {
                var local = file.takeIf { it.isFile && it.length() in 1 until 4_000_000 }?.readBytes()
                // A save deleted here on purpose (SUPPRIMER LA SAUVEGARDE) goes up as an empty file: the other devices
                // delete theirs too, instead of the cloud bringing it back.
                val deletedHere = fileName in deleted(context)
                if (deletedHere && local != null) clearDeleted(context, fileName) // played again since
                else if (deletedHere) local = ByteArray(0)
                // A save uploaded by its file name (before game keys) is the game's when there is none under its key.
                val d = cloud[key] ?: cloud[fileName]
                val localHash = local?.let(::hash)
                val cloudHash = d?.str("hash")
                if (local != null && local.isEmpty() && (d == null || cloudHash == EMPTY)) {
                    manifest.put(key, EMPTY)
                    clearDeleted(context, fileName)
                    continue
                }
                if (local == null && cloudHash == EMPTY) {
                    manifest.put(key, EMPTY) // deleted everywhere: nothing to bring back
                    continue
                }
                val synced = manifest.optString(key).ifEmpty { null }
                val syncedCore = manifest.optString("core:$key").ifEmpty { null }
                val localCore = local?.let(::coreHash)
                val cloudCore = d?.str("core")
                val same = localHash == cloudHash || (localCore != null && localCore == cloudCore)
                if (same) {
                    if (localHash != null) manifest.put(key, localHash).put("core:$key", localCore)
                    continue
                }
                var localChanged = localHash != null && localHash != synced
                if (localChanged && syncedCore != null) localChanged = localCore != syncedCore
                var cloudChanged = cloudHash != null && cloudHash != synced
                if (cloudChanged && syncedCore != null && cloudCore != null) cloudChanged = cloudCore != syncedCore
                when {
                    local != null && (cloudHash == null || (localChanged && !cloudChanged)) -> {
                        s.upload(key, local, localHash!!, if (local.isEmpty()) System.currentTimeMillis() else file.lastModified(), fileName)
                        manifest.put(key, localHash).put("core:$key", localCore)
                        if (local.isEmpty()) clearDeleted(context, fileName)
                        sent++
                    }
                    d != null && (local == null || (cloudChanged && !localChanged)) -> {
                        val theirs = s.download(d)
                        write(context, file, theirs, keepOld = local != null)
                        manifest.put(key, cloudHash).put("core:$key", coreHash(theirs))
                        received++
                    }
                    local != null && d != null -> {
                        // Changed on both sides: the save written last goes on, the other is kept in backups/cloud.
                        val theirs = s.download(d)
                        val cloudDate = d.time("modifiedAt").takeIf { it > 0 } ?: d.time("updatedAt")
                        val localDate = if (local.isEmpty()) System.currentTimeMillis() else file.lastModified()
                        if (local.isEmpty()) clearDeleted(context, fileName)
                        if (localDate >= cloudDate) {
                            backup(context, fileName, "cloud", theirs)
                            s.upload(key, local, localHash!!, localDate, fileName)
                            manifest.put(key, localHash).put("core:$key", localCore)
                        } else {
                            write(context, file, theirs, keepOld = true)
                            manifest.put(key, cloudHash).put("core:$key", coreHash(theirs))
                        }
                        conflicts++
                    }
                }
            } catch (e: ApiError) {
                throw e
            } catch (e: Exception) {
                if (firstError == null) firstError = "${game.title} : ${e.message}"
            }
        }
        val bankLine = s.syncBank(bank, cloud[BANK], manifest)
        runCatching { manifestFile.writeText(manifest.toString()) }
        firstError?.let { throw IllegalStateException(it) }
        val parts = listOfNotNull(
            received.takeIf { it > 0 }?.let { "$it reçue${if (it > 1) "s" else ""}" },
            sent.takeIf { it > 0 }?.let { "$it envoyée${if (it > 1) "s" else ""}" },
            conflicts.takeIf { it > 0 }?.let { "$it en double (l'autre copie est gardée)" },
            bankLine,
        )
        return if (parts.isEmpty()) "Tout est à jour." else parts.joinToString(", ").replaceFirstChar { it.uppercase() } + "."
    }

    /** The bank: the cloud's merged in when it changed since the last sync; this one goes up when the cloud's lacks
     * something of it (a creature, or one gone). */
    private fun Store.syncBank(bank: BankStore, doc: Doc?, manifest: JSONObject): String? {
        var line: String? = null
        var cloudHasAll = false
        val cloudHash = doc?.str("hash")
        // Nothing moved on either side since the last sync: nothing to do.
        if (cloudHash != null && cloudHash == manifest.optString(BANK) && hash(bank.cloudPayload()) == manifest.optString("bank:here")) return null
        if (doc != null && cloudHash != null) {
            val before = bank.entries.map { it.id }
            cloudHasAll = bank.mergeCloud(download(doc))
            if (bank.entries.map { it.id } != before) line = "banque fusionnée"
        }
        val empty = bank.entries.isEmpty() && bank.removed.isEmpty()
        if (!cloudHasAll && !(empty && doc == null)) {
            val payload = bank.cloudPayload()
            val sum = hash(payload)
            upload(BANK, payload, sum, System.currentTimeMillis())
            manifest.put(BANK, sum).put("bank:here", sum)
            if (line == null) line = "banque envoyée"
        } else if (cloudHash != null) {
            manifest.put(BANK, cloudHash).put("bank:here", hash(bank.cloudPayload()))
        }
        return line
    }

    // ---- Deleted saves

    private val EMPTY = hash(ByteArray(0))

    private fun deleted(context: Context): Set<String> = store(context).getStringSet("deletedSaves", emptySet()) ?: emptySet()

    private fun clearDeleted(context: Context, file: String) {
        store(context).edit().putStringSet("deletedSaves", deleted(context) - file).apply()
    }

    /** SUPPRIMER LA SAUVEGARDE: the save moved to backups/supprimees, and gone from the account at the next sync. */
    fun deleteSave(context: Context, game: Game): Boolean {
        val library = GameLibrary(context)
        val file = library.saveFile(game)
        if (!file.isFile) return false
        val dir = File(context.filesDir, "backups/supprimees").apply { mkdirs() }
        val stamp = SimpleDateFormat("yyyy-MM-dd-HHmmss", Locale.US).format(Date())
        val copy = File(dir, "${game.id}-$stamp.sav")
        if (!file.renameTo(copy)) { file.copyTo(copy, overwrite = true); file.delete() }
        store(context).edit().putStringSet("deletedSaves", deleted(context) + file.name).apply()
        return true
    }

    private fun backupDir(context: Context) = File(context.filesDir, "backups/cloud")

    private fun backup(context: Context, name: String, tag: String, data: ByteArray) {
        val dir = backupDir(context).apply { mkdirs() }
        val stamp = SimpleDateFormat("yyyy-MM-dd-HHmmss", Locale.US).format(Date())
        File(dir, "${name.substringBeforeLast('.')}-$tag-$stamp.${name.substringAfterLast('.')}").writeBytes(data)
    }

    private fun write(context: Context, file: File, data: ByteArray, keepOld: Boolean) {
        if (keepOld && file.isFile && file.length() > 0) backup(context, file.name, "avant-cloud", file.readBytes())
        if (data.isEmpty()) {
            file.delete() // deleted on another device: this one goes too (its copy kept above)
            return
        }
        file.parentFile?.mkdirs()
        val tmp = File(file.parentFile, file.name + ".cloud-tmp")
        tmp.writeBytes(data)
        if (!tmp.renameTo(file)) {
            file.writeBytes(data)
            tmp.delete()
        }
    }
}
