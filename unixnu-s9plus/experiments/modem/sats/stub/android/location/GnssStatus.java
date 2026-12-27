package android.location; public final class GnssStatus { public int getSatelliteCount(){return 0;} public float getCn0DbHz(int i){return 0;} public boolean usedInFix(int i){return false;}
 public static abstract class Callback { public void onStarted(){} public void onStopped(){} public void onFirstFix(int t){} public void onSatelliteStatusChanged(GnssStatus s){} } }
