const issuer = "https://token.actions.githubusercontent.com";
const audience = "https://id-check.hokroute.workers.dev/entitlement";
const repository = "lizardpeter/modern-warfare-3-decomp";
const repositoryId = "1421153079";
const branch = "refs/heads/main";
const workflow = `${repository}/.github/workflows/startup-smoke.yml@${branch}`;
const product = "9MWLCKRNH7LC";

function decode(segment) {
    return Uint8Array.from(atob(segment.replaceAll("-", "+").replaceAll("_", "/")), c => c.charCodeAt(0));
}

async function authenticate(header, signingKeys) {
    const match = /^Bearer ([\w-]+)\.([\w-]+)\.([\w-]+)$/.exec(header ?? "");
    if (!match || header.length > 16384) return false;

    const [, encodedHeader, encodedClaims, encodedSignature] = match;
    const decoder = new TextDecoder("utf-8", { fatal: true });
    let metadata, claims, signature;
    try {
        metadata = JSON.parse(decoder.decode(decode(encodedHeader)));
        claims = JSON.parse(decoder.decode(decode(encodedClaims)));
        signature = decode(encodedSignature);
    } catch {
        return false;
    }

    const now = Date.now() / 1000;
    if (metadata?.alg !== "RS256" || typeof metadata.kid !== "string" ||
        claims?.iss !== issuer || claims.aud !== audience ||
        claims.repository !== repository || claims.repository_id !== repositoryId ||
        claims.workflow_ref !== workflow || claims.ref !== branch ||
        !["push", "workflow_dispatch"].includes(claims.event_name) ||
        !Number.isSafeInteger(claims.exp) || claims.exp <= now ||
        !Number.isSafeInteger(claims.nbf) || claims.nbf > now)
        return false;

    const keys = JSON.parse(signingKeys ?? "[]");
    if (!Array.isArray(keys) || !keys.length) throw new Error("signing_keys_unavailable");
    const jwk = keys.find(key => key.kid === metadata.kid && key.kty === "RSA" && key.alg === "RS256");
    if (!jwk) throw new Error("signing_key_unknown");
    const algorithm = { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" };
    try {
        const key = await crypto.subtle.importKey("jwk", jwk, algorithm, false, ["verify"]);
        const input = new TextEncoder().encode(`${encodedHeader}.${encodedClaims}`);
        return await crypto.subtle.verify(algorithm, key, signature, input);
    } catch {
        throw new Error("signature_verifier_unavailable");
    }
}

function result(status, approved = false, error) {
    return Response.json(approved ? { approved, product } : { approved, error }, {
        status, headers: { "Cache-Control": "no-store" },
    });
}

export default {
    async fetch(request, env) {
        const url = new URL(request.url);
        if (url.pathname !== "/entitlement") {
            // Preserve the original ID lookup. The launch check uses /entitlement.
            const ids = url.searchParams.getAll("id");
            const matches = ids.length === 1 && ids[0] === env.LEGACY_ID;
            return new Response(matches ? "TRUE" : "FALSE", {
                headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" },
            });
        }
        if (request.method !== "GET") return result(405);

        try {
            if (!await authenticate(request.headers.get("Authorization"), env.GITHUB_ACTIONS_JWKS))
                return result(401);
        } catch (error) {
            const reason = error.message.startsWith("signing_") || error.message === "signature_verifier_unavailable"
                ? error.message : "verification_unavailable";
            return result(503, false, reason);
        }

        const products = url.searchParams.getAll("product");
        const approved = /^[0-9]+$/.test(env.APPROVED_MW3_ACCOUNT ?? "") &&
            products.length === 1 && products[0] === product;
        return approved ? result(200, true) : result(403);
    },
};
