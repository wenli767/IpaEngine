package dev.idroid.panel;

import java.io.IOException;
public final class ReleaseVersionTest {
    static final String ASSET = "IpaEngine-v0.3.18.apk";
    static String line(long code) { return "IPAEngine-Release: versionCode=" + code + " asset=" + ASSET
        + " sha256=" + "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; }
    static void expectRejected(String s) throws Exception {
        try { ReleaseVersion.read(s, ASSET); throw new AssertionError(s); }
        catch (IOException expected) {}
    }
    public static void main(String[] args) throws Exception {
        long code = ReleaseVersion.read("Experimental\n" + line(103115), ASSET);
        if (!ReleaseVersion.isNewer(code, 103114) || ReleaseVersion.isNewer(code, code)
                || ReleaseVersion.isNewer(code, 103116)) throw new AssertionError("ordering");
        expectRejected(""); expectRejected(line(103115)+"\n"+line(103116));
        expectRejected(line(103115).replace(ASSET,"other.apk"));
        expectRejected(line(0)); expectRejected(line(2100000001L));
        expectRejected(line(103115).replace("sha256=", "checksum="));
        try { ReleaseVersion.isNewer(code, -1); throw new AssertionError(); }
        catch (IOException expected) {}
        System.out.println("Release versionCode tests passed");
    }
}
