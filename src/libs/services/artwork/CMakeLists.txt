
add_library(lmsartwork STATIC
	impl/ArtworkService.cpp
	impl/ImageCache.cpp
	)

target_include_directories(lmsartwork INTERFACE
	include
	)

target_include_directories(lmsartwork PRIVATE
	include
	impl
	)

target_link_libraries(lmsartwork PRIVATE
	lmsaudio
	lmsimage
	)

target_link_libraries(lmsartwork PUBLIC
	lmsdatabase
	lmsimage
	lmscore
	)
