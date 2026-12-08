
add_library(lmsscrobbling STATIC
	impl/lastfm/LastFmBackend.cpp
	impl/lastfm/LastFmUtils.cpp
	impl/lastfm/ScrobblingsSynchronizer.cpp
	impl/listenbrainz/ListenBrainzBackend.cpp
	impl/listenbrainz/ListenBrainzUtils.cpp
	impl/listenbrainz/ListensParser.cpp
	impl/listenbrainz/ListensSynchronizer.cpp
	impl/listenbrainz/ListenTypes.cpp
	impl/ScrobblingService.cpp
	impl/Utils.cpp
	)

target_include_directories(lmsscrobbling INTERFACE
	include
	)

target_include_directories(lmsscrobbling PRIVATE
	include
	impl
	)

target_link_libraries(lmsscrobbling PRIVATE
	lmscore
	)

target_link_libraries(lmsscrobbling PUBLIC
	lmsdatabase
	)

if(BUILD_TESTING)
	add_subdirectory(test)
endif()
