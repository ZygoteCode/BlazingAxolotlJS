const crypto = require('crypto');
// Load the native addon
const native = require('./build/Release/blazing_axolotl_native');
const axolotl = new native.BlazingAxolotl();

class BlazingAxolotl {
    static HASH_SIZE = 32;
    static SALT_SIZE = 32;
    static TOTAL_SIZE = 64;

    /**
     * Generates a hash + salt blob.
     * @param {Buffer|string} input 
     * @returns {Buffer} 64-byte blob [Salt(32) | Hash(32)]
     */
    static computeHash(input) {
        const inputBuf = Buffer.isBuffer(input) ? input : Buffer.from(input);
        const salt = crypto.randomBytes(this.SALT_SIZE);
        
        // Execute the AVX2 hardened core
        const hash = axolotl.internalComputeHash(inputBuf, salt);
        
        return Buffer.concat([salt, hash]);
    }

    /**
     * Verifies if input matches the stored blob using constant-time comparison.
     */
    static verifyHash(input, storedBlob) {
        if (!storedBlob || storedBlob.length !== this.TOTAL_SIZE) return false;

        const inputBuf = Buffer.isBuffer(input) ? input : Buffer.from(input);
        const salt = storedBlob.subarray(0, this.SALT_SIZE);
        const originalHash = storedBlob.subarray(this.SALT_SIZE);

        const computedHash = axolotl.internalComputeHash(inputBuf, salt);

        // Constant-time comparison to prevent side-channel attacks
        return crypto.timingSafeEqual(originalHash, computedHash);
    }
}

// =============================================================================
// TEST SUITE
// =============================================================================

function runTests() {
    console.log("🚀 Starting BlazingAxolotl AVX2 Test Suite...");
    
    const password = "SuperSecretPassword123!";
    const wrongPassword = "WrongPassword123!";

    // Test 1: Hashing
    console.time("Execution Time");
    const blob = BlazingAxolotl.computeHash(password);
    console.timeEnd("Execution Time");
    
    console.log(`Blob Generated (Base64): ${blob.toString('base64').substring(0, 32)}...`);

    // Test 2: Verification (Success)
    const isValid = BlazingAxolotl.verifyHash(password, blob);
    console.log(`Verification (Correct Data): ${isValid ? "✅ PASSED" : "❌ FAILED"}`);

    // Test 3: Verification (Failure)
    const isInvalid = BlazingAxolotl.verifyHash(wrongPassword, blob);
    console.log(`Verification (Incorrect Data): ${!isInvalid ? "✅ PASSED (Rejected)" : "❌ FAILED (Accepted wrong data)"}`);

    // Test 4: Performance Stress Test
    const iterations = 100000;
    console.log(`\n🔥 Running ${iterations} iterations stress test...`);
    console.time(`${iterations} hashes`);
    for(let i = 0; i < iterations; i++) {
        BlazingAxolotl.computeHash("test-performance-" + i);
    }
    console.timeEnd(`${iterations} hashes`);
}

runTests();