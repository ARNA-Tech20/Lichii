// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import java.io.File
import java.io.IOException
import java.io.InputStream

/**
 * Arnix: a folder that the player picked with Android's folder picker. DocumentFile shows a folder
 * it could not list as an empty one and a copy that failed as done; for saves that is the
 * difference between "nothing there yet" and losing one, so everything here throws instead.
 * Call it off the main thread.
 */
class ArnixFolder private constructor(
    private val context: Context,
    private val tree: Uri,
    private val id: String
) {
    data class Entry(val id: String, val name: String, val isFolder: Boolean)

    private val resolver get() = context.contentResolver

    private fun uri(documentId: String): Uri =
        DocumentsContract.buildDocumentUriUsingTree(tree, documentId)

    private fun query(uri: Uri): List<Entry> {
        val columns =
            arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE)
        // A cloud app may answer with what it has so far and go on loading.
        for (attempt in 0 until 20) {
            val cursor = resolver.query(uri, columns, null, null, null)
                ?: throw IOException("the shared folder can't be opened")
            cursor.use {
                it.extras?.getString(DocumentsContract.EXTRA_ERROR)?.let { error -> throw IOException(error) }
                if (it.extras?.getBoolean(DocumentsContract.EXTRA_LOADING) != true) {
                    return buildList {
                        while (it.moveToNext()) {
                            val name = it.getString(1) ?: continue
                            add(Entry(it.getString(0), name, it.getString(2) == Document.MIME_TYPE_DIR))
                        }
                    }
                }
            }
            Thread.sleep(500)
        }
        throw IOException("the shared folder takes too long to answer")
    }

    val name: String get() = query(uri(id)).firstOrNull()?.name ?: ""

    fun list(): List<Entry> = query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id))

    private fun find(name: String): Entry? = list().firstOrNull { it.name == name }

    fun folder(name: String): ArnixFolder? =
        find(name)?.takeIf { it.isFolder }?.let { ArnixFolder(context, tree, it.id) }

    fun folderOrNew(name: String): ArnixFolder = folder(name) ?: create(name, Document.MIME_TYPE_DIR)

    private fun create(name: String, type: String): ArnixFolder {
        val created = DocumentsContract.createDocument(resolver, uri(id), type, name)
            ?: throw IOException("$name could not be made in the shared folder")
        var result = ArnixFolder(context, tree, DocumentsContract.getDocumentId(created))
        if (result.name != name) {
            // Some apps add an extension of their own; the other device looks for the exact name.
            val renamed = DocumentsContract.renameDocument(resolver, created, name)
            if (renamed != null) {
                result = ArnixFolder(context, tree, DocumentsContract.getDocumentId(renamed))
            }
            if (result.name != name) {
                throw IOException("the shared folder's app changed the name $name")
            }
        }
        return result
    }

    fun delete(name: String) {
        val entry = find(name) ?: return
        DocumentsContract.deleteDocument(resolver, uri(entry.id))
        if (find(name) != null) {
            throw IOException("$name in the shared folder could not be replaced")
        }
    }

    /** Not every app that shows its folders here can do this. */
    fun rename(from: String, to: String) {
        val entry = find(from) ?: throw IOException("$from is gone")
        DocumentsContract.renameDocument(resolver, uri(entry.id), to)
        if (find(to) == null) throw IOException("$from could not be renamed")
    }

    fun open(entry: Entry): InputStream =
        resolver.openInputStream(uri(entry.id)) ?: throw IOException("${entry.name} could not be read")

    fun read(name: String): ByteArray? = find(name)?.let { open(it).use { input -> input.readBytes() } }

    /** Writes the file, then reads it back: a full or offline drive must not pass for a copy. */
    fun write(name: String, content: ByteArray, existing: List<Entry> = list()) {
        val target = existing.firstOrNull { it.name == name }?.id
            ?: create(name, "application/octet-stream").id
        (resolver.openOutputStream(uri(target), "wt") ?: throw IOException("$name could not be written"))
            .use { it.write(content) }
        val stored = (resolver.openInputStream(uri(target)) ?: throw IOException("$name could not be read"))
            .use { it.readBytes() }
        if (!stored.contentEquals(content)) {
            throw IOException("$name did not arrive complete in the shared folder")
        }
    }

    /** Copies everything in here to a local folder. */
    fun copyTo(target: File) {
        if (!target.isDirectory && !target.mkdirs()) {
            throw IOException("no room on this device")
        }
        for (entry in list()) {
            // A name is one step down from here, never a way out of the target.
            if (entry.name == "." || entry.name == ".." || entry.name.contains('/')) continue
            val file = File(target, entry.name)
            if (entry.isFolder) {
                ArnixFolder(context, tree, entry.id).copyTo(file)
            } else {
                open(entry).use { input -> file.outputStream().use { input.copyTo(it) } }
            }
        }
    }

    /** Copies everything in a local folder here. */
    fun copyFrom(source: File) {
        val files = source.listFiles() ?: throw IOException("this device's save could not be read")
        val existing = list()
        for (file in files) {
            if (file.isDirectory) {
                folderOrNew(file.name).copyFrom(file)
            } else {
                write(file.name, file.readBytes(), existing)
            }
        }
    }

    companion object {
        fun of(context: Context, tree: Uri) =
            ArnixFolder(context.applicationContext, tree, DocumentsContract.getTreeDocumentId(tree))
    }
}
