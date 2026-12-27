package android.location; public interface LocationListener { void onLocationChanged(Location l); default void onProviderEnabled(String p){} default void onProviderDisabled(String p){} }
