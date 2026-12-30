package org.n2t.android

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.security.GeneralSecurityException
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey

class HostProfilesTest {
    private fun newKey(): SecretKey = KeyGenerator.getInstance("AES").apply { init(256) }.generateKey()
    private val key = newKey()
    private val profile = HostProfile("Desk \"工作\"", "desk.local", 7420, "a1".repeat(32), "B2".repeat(32))
    private val ssh = HostProfile("Desk SSH", "desk.local", 22, "", "", "alice", "SHA256:" + "A".repeat(43))

    @Test fun previousTcpJsonStillLoads() {
        val json = """{"version":1,"hosts":[{"name":"Desk","host":"desk.local","port":7420,
            "pin":"${profile.pin}","psk":"${profile.psk}"}]}"""
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, key)
        val bytes = cipher.iv + cipher.doFinal(json.toByteArray())
        assertEquals(listOf(profile.copy(name = "Desk")), HostProfiles.decrypt(bytes, key))
    }

    @Test fun replacementMatchesAddressTransportAndSshAccount() {
        assertTrue(profile.sameEndpoint(profile.copy(name = "New", host = "DESK.local", pin = profile.psk)))
        assertFalse(profile.sameEndpoint(profile.copy(port = 22)))
        assertFalse(profile.copy(host = "fe80::1%eth0").sameEndpoint(profile.copy(host = "fe80::1%ETH0")))
        assertFalse(profile.sameEndpoint(ssh.copy(port = profile.port)))
        assertFalse(ssh.sameEndpoint(ssh.copy(sshUser = "bob")))
        assertTrue(ssh.sameEndpoint(ssh.copy(sshHostKey = "SHA256:" + "B".repeat(43))))
    }

    @Test fun encryptedJsonRoundTrip() {
        val profiles = listOf(profile, ssh, profile.copy(name = "Laptop", host = "::1", port = 65535))
        val bytes = HostProfiles.encrypt(profiles, key)
        assertEquals(profiles, HostProfiles.decrypt(bytes, key))
        assertEquals(emptyList<HostProfile>(), HostProfiles.decrypt(HostProfiles.encrypt(emptyList(), key), key))
        assertFalse(bytes.contentEquals(HostProfiles.encrypt(profiles, key)))
        for (value in listOf(profile.name, profile.host, profile.pin, profile.psk)) {
            assertFalse(bytes.decodeToString().contains(value))
            assertFalse(profile.toString().contains(value))
        }
    }

    @Test fun unreadableStorageFailsClosed() {
        val bytes = HostProfiles.encrypt(listOf(profile), key)
        assertThrows(GeneralSecurityException::class.java) { HostProfiles.decrypt(bytes, newKey()) }
        assertThrows(IllegalArgumentException::class.java) { HostProfiles.decrypt(ByteArray(0), key) }
        for (i in listOf(0, bytes.size / 2, bytes.lastIndex)) {
            val modified = bytes.clone()
            modified[i] = (modified[i].toInt() xor 1).toByte()
            assertThrows(GeneralSecurityException::class.java) { HostProfiles.decrypt(modified, key) }
        }
    }

    @Test fun invalidSettingsAreRejected() {
        assertThrows(IllegalArgumentException::class.java) { profile.copy(name = " ") }
        assertThrows(IllegalArgumentException::class.java) { profile.copy(host = "desk\u0000") }
        assertThrows(IllegalArgumentException::class.java) { profile.copy(port = 65536) }
        assertThrows(IllegalArgumentException::class.java) { profile.copy(pin = "0") }
        assertThrows(IllegalArgumentException::class.java) { profile.copy(psk = "z".repeat(64)) }
        assertThrows(IllegalArgumentException::class.java) { profile.copy(sshHostKey = ssh.sshHostKey) }
        assertThrows(IllegalArgumentException::class.java) { ssh.copy(sshHostKey = null) }
        assertThrows(IllegalArgumentException::class.java) { ssh.copy(sshUser = "-bad") }
        assertThrows(IllegalArgumentException::class.java) { ssh.copy(sshHostKey = "unknown") }
        assertThrows(IllegalArgumentException::class.java) { ssh.copy(psk = profile.psk) }
    }
}
