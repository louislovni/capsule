package app.capsule.android

import android.content.Context
import android.graphics.BitmapFactory
import androidx.compose.foundation.Image
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/** The Pokédex's pictures: the same as the iPhone's (DexStore.sprite, the Black / White sprites of the PokeAPI
 * sprites project), fetched once and kept in the app's cache folder; none ships with the app. */
object Sprites {
    private const val BASE = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-v/black-white/"
    private val memory = object : android.util.LruCache<String, ImageBitmap>(400) {}
    private val failed = HashSet<String>()
    private val gate = Semaphore(6)

    private fun key(dex: Int, shiny: Boolean) = (if (shiny) "shiny/" else "") + "$dex"

    fun cached(dex: Int, shiny: Boolean): ImageBitmap? = memory.get(key(dex, shiny))

    /** The sprite (from memory, the cache folder, or the network once); null when it can't be had (offline). */
    suspend fun load(context: Context, dex: Int, shiny: Boolean): ImageBitmap? {
        val key = key(dex, shiny)
        memory.get(key)?.let { return it }
        synchronized(failed) { if (key in failed) return null }
        return gate.withPermit {
            withContext(Dispatchers.IO) {
                val file = File(context.cacheDir, "sprites/" + key.replace('/', '_') + ".png")
                val bytes = file.takeIf { it.length() > 0 }?.readBytes() ?: runCatching {
                    // (from 650, the 3DS's species: the PokeAPI sprites' own pixel art, in Black / White's style)
                    val base = if (dex > 649) "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/" else BASE
                    val conn = (URL("$base$key.png").openConnection() as HttpURLConnection).apply {
                        connectTimeout = 10_000
                        readTimeout = 20_000
                    }
                    try {
                        if (conn.responseCode != 200) null
                        else conn.inputStream.use { it.readBytes() }.also { data ->
                            file.parentFile?.mkdirs()
                            val tmp = File(file.path + ".tmp")
                            tmp.writeBytes(data)
                            tmp.renameTo(file)
                        }
                    } finally {
                        conn.disconnect()
                    }
                }.getOrNull()
                val bitmap = bytes?.let { BitmapFactory.decodeByteArray(it, 0, it.size) }?.asImageBitmap()
                if (bitmap != null) memory.put(key, bitmap) else synchronized(failed) { failed += key }
                bitmap
            }
        }
    }
}

/** A creature's sprite, pixel-sharp; [known] false draws its silhouette (seen, not caught). Nothing while it loads. */
@Composable
fun MonSprite(dex: Int, modifier: Modifier = Modifier, shiny: Boolean = false, known: Boolean = true) {
    val context = LocalContext.current
    var image by remember(dex, shiny) { mutableStateOf(Sprites.cached(dex, shiny)) }
    LaunchedEffect(dex, shiny) { if (image == null) image = Sprites.load(context, dex, shiny) }
    val bitmap = image ?: return
    Image(
        painter = remember(bitmap) { BitmapPainter(bitmap, filterQuality = FilterQuality.None) },
        contentDescription = null,
        modifier = modifier,
        contentScale = ContentScale.Fit,
        colorFilter = if (known) null else ColorFilter.tint(Color.Black.copy(alpha = 0.55f)),
    )
}
