package com.albumdisplay.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.material3.MaterialTheme
import com.albumdisplay.app.nav.AppNav

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val graph = (application as AlbumApp).graph
        setContent {
            MaterialTheme { AppNav(graph, onExit = ::finish) }
        }
    }
}
