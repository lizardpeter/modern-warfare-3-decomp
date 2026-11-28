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

async function authenticate(header) {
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

    const response = await fetch(`${issuer}/.well-known/jwks`, {
        redirect: "error",
        signal: AbortSignal.timeout(5000),
    });
    if (!response.ok) throw new Error("GitHub signing keys unavailable");
    const { keys } = await response.json();
    const jwk = keys.find(key => key.kid === metadata.kid && key.kty === "RSA");
    if (!jwk) return false;
    const algorithm = { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" };
    const key = await crypto.subtle.importKey("jwk", jwk, algorithm, false, ["verify"]);
    const input = new TextEncoder().encode(`${encodedHeader}.${encodedClaims}`);
    return crypto.subtle.verify(algorithm, key, signature, input);
}

function result(status, approved = false) {
    return Response.json(approved ? { approved, product } : { approved }, {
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
            if (!await authenticate(request.headers.get("Authorization"))) return result(401);
        } catch {
            return result(503);
        }

        const products = url.searchParams.getAll("product");
        const approved = /^[0-9]+$/.test(env.APPROVED_MW3_ACCOUNT ?? "") &&
            products.length === 1 && products[0] === product;
        return approved ? result(200, true) : result(403);
    },
};
