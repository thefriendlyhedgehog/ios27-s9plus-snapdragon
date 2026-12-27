package android.location; public class LocationManager { public boolean isProviderEnabled(String p){return false;} public boolean registerGnssStatusCallback(GnssStatus.Callback c,android.os.Handler h){return false;}
 public void requestLocationUpdates(String p,long t,float d,LocationListener l,android.os.Looper lo){} public void removeUpdates(LocationListener l){} }
