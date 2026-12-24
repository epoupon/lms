add_library(lmsdatabase STATIC
	impl/objects/detail/ArtistUtils.cpp
	impl/objects/detail/Types.cpp
	impl/objects/Artist.cpp
	impl/objects/ArtistFeedback.cpp
	impl/objects/ArtistFeedbackBackendSync.cpp
	impl/objects/ArtistInfo.cpp
	impl/objects/Artwork.cpp
	impl/objects/AuthToken.cpp
	impl/objects/Cluster.cpp
	impl/objects/Directory.cpp
	impl/objects/FilterExpr.cpp
	impl/objects/FilterExprCompiler.cpp
	impl/objects/Genre.cpp
	impl/objects/Grouping.cpp
	impl/objects/Image.cpp
	impl/objects/Language.cpp
	impl/objects/Listen.cpp
	impl/objects/ListenBackendSync.cpp
	impl/objects/MediaLibrary.cpp
	impl/objects/Medium.cpp
	impl/objects/Mood.cpp
	impl/objects/Movement.cpp
	impl/objects/PlayListFile.cpp
	impl/objects/PlayQueue.cpp
	impl/objects/Podcast.cpp
	impl/objects/PodcastEpisode.cpp
	impl/objects/RatedArtist.cpp
	impl/objects/RatedRelease.cpp
	impl/objects/RatedTrack.cpp
	impl/objects/Release.cpp
	impl/objects/ReleaseArtistLink.cpp
	impl/objects/ReleaseFeedback.cpp
	impl/objects/ReleaseFeedbackBackendSync.cpp
	impl/objects/ScanSettings.cpp
	impl/objects/ServerInfo.cpp
	impl/objects/Track.cpp
	impl/objects/TrackArtistLink.cpp
	impl/objects/TrackBookmark.cpp
	impl/objects/TrackEmbeddedImage.cpp
	impl/objects/TrackEmbeddedImageLink.cpp
	impl/objects/TrackFeedback.cpp
	impl/objects/TrackFeedbackBackendSync.cpp
	impl/objects/TrackList.cpp
	impl/objects/TrackLyrics.cpp
	impl/objects/TrackMusicNNEmbeddings.cpp
	impl/objects/Types.cpp
	impl/objects/UIState.cpp
	impl/objects/User.cpp
	impl/objects/Work.cpp
	impl/profiling/QueryProfiler.cpp
	impl/profiling/ScopedQueryProfiler.cpp
	impl/ConnectionPool.cpp
	impl/Db.cpp
	impl/IdType.cpp
	impl/JoinSet.cpp
	impl/Migration.cpp
	impl/Schema.cpp
	impl/Session.cpp
	impl/SqlFragment.cpp
	impl/Transaction.cpp
	impl/Utils.cpp
	)

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
	target_sources(lmsdatabase PRIVATE impl/TransactionChecker.cpp)
endif()

target_include_directories(lmsdatabase INTERFACE
	include
	)

target_include_directories(lmsdatabase PRIVATE
	impl
	include
	)

target_link_libraries(lmsdatabase PRIVATE
	lmsmath
	Wt::DboSqlite3
	)

target_link_libraries(lmsdatabase PUBLIC
	lmscore
	Wt::Dbo
	)

if(BUILD_TESTING OR BUILD_BENCHMARKS)
	add_subdirectory(testutils)
endif()

if(BUILD_TESTING)
	add_subdirectory(test)
endif()

if (BUILD_BENCHMARKS)
	add_subdirectory(bench)
endif()
