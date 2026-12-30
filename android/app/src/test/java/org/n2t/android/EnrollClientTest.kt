package org.n2t.android

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.DataInputStream
import java.io.IOException
import java.net.InetAddress
import java.net.ServerSocket
import java.util.concurrent.FutureTask
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread

private val nonce = "0123456789abcdef".repeat(4)
private const val publicKey = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4f"
private val token = "FA01".repeat(16)
private const val proof = "3c90d639974d9ebd4430ba90b5e494d5663aa0ca051dcd9359572df587ae6b4f"
private val request = "$proof $publicKey n2t-android\n".toByteArray()

class EnrollClientTest {
    private val output = ByteArrayOutputStream()

    private fun handshake(data: String, key: String = publicKey) {
        EnrollClient("localhost", PairUri.Enrollment(1, token)).use {
            it.handshake(key, DataInputStream(data.byteInputStream()), output)
        }
    }

    @Test fun sendsExactHmacAndKeyLine() {
        handshake("$nonce\nOK\n")
        assertArrayEquals(request, output.toByteArray())
    }

    @Test fun rejectsMalformedChallengesWithoutSendingTheKey() {
        for (challenge in listOf("", nonce, nonce.drop(1) + "\n", nonce + "0\n", nonce + "\r\n",
                nonce.uppercase() + "\n", "z" + nonce.drop(1) + "\n")) {
            assertThrows(IOException::class.java) { handshake(challenge) }
        }
        assertEquals(0, output.size())
    }

    @Test fun rejectsExtraLinesAndOversizedKeys() {
        for (key in listOf("$publicKey\n$publicKey", publicKey + "x".repeat(512))) {
            assertThrows(IllegalArgumentException::class.java) { handshake("$nonce\nOK\n", key) }
        }
        assertEquals(0, output.size())
    }

    @Test fun requiresExactAcknowledgment() {
        for (reply in listOf("", "OK", "ok\n", "OK\r\n", "OK \n", "NO\n")) {
            assertThrows(IOException::class.java) { handshake("$nonce\n$reply") }
        }
    }
}

class EnrollLoopbackTest {
    private fun exchange(reply: String): Result<Unit> {
        val loopback = InetAddress.getLoopbackAddress()
        return ServerSocket(0, 1, loopback).use { server ->
            server.soTimeout = 5_000
            val enrollment = PairUri.Enrollment(server.localPort, token)
            EnrollClient(requireNotNull(loopback.hostAddress), enrollment).use { client ->
                val result = FutureTask { runCatching { client.enroll(publicKey) } }
                thread(isDaemon = true) { result.run() }
                server.accept().use { peer ->
                    peer.soTimeout = 5_000
                    val output = peer.getOutputStream()
                    output.write(nonce.take(21).toByteArray())
                    output.write((nonce.drop(21) + "\n").toByteArray())
                    val input = DataInputStream(peer.getInputStream())
                    assertArrayEquals(request, ByteArray(request.size).also(input::readFully))
                    output.write(reply.toByteArray())
                    assertEquals(-1, input.read())
                }
                result.get(6, TimeUnit.SECONDS)
            }
        }
    }

    @Test fun pairsOverLoopback() {
        exchange("OK\n").getOrThrow()
        assertTrue(exchange("NO\n").exceptionOrNull() is IOException)
    }
}
